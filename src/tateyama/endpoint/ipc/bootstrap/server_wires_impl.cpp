/*
 * Copyright 2018-2024 Project Tsurugi.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "server_wires_impl.h"

namespace tateyama::endpoint::ipc::bootstrap {

server_wire_container_impl::resultset_wire_container_impl::annex::annex(std::size_t size) {
    buffer_.reserve(size);
    read_point_ = buffer_.cbegin();
}

bool server_wire_container_impl::resultset_wire_container_impl::annex::is_room(std::size_t length) {
    std::unique_lock<std::mutex> lock(mtx_chunks_);
    if (buffer_.capacity() < (write_pos_ + chunk_size_ + length)) {
        full_ = true;
        cnd_chunks_.notify_one();
        return false;
    }
    return true;
}

void server_wire_container_impl::resultset_wire_container_impl::annex::write(char const* data, std::size_t length) {
    buffer_.insert(write_pos_ + chunk_size_, data, length);
    chunk_size_ += length;
}

void server_wire_container_impl::resultset_wire_container_impl::annex::flush() {
    std::unique_lock<std::mutex> lock(mtx_chunks_);
    if (chunk_size_ > 0) {
        chunks_.push(chunk_size_);
        cnd_chunks_.notify_one();
    }
    write_pos_ += chunk_size_;
    chunk_size_ = 0;
}

void server_wire_container_impl::resultset_wire_container_impl::annex::notify() {
    std::unique_lock<std::mutex> lock(mtx_chunks_);
    cnd_chunks_.notify_one();
}

bool server_wire_container_impl::resultset_wire_container_impl::annex::transfer(tateyama::common::wire::shm_resultset_wire* wire, const std::atomic_bool& released) {
    while (!exhausted()) {
        std::unique_lock<std::mutex> lock(mtx_chunks_);
        if (chunks_.empty() && !full_ && !released) {
            cnd_chunks_.wait(lock, [this, &released]{ return !chunks_.empty() || full_ || released; });
        }
        if (!chunks_.empty()) {
            std::size_t record_size = chunks_.front();
            chunks_.pop();
            lock.unlock();
            if (wire->wait_room(record_size)) {
                return false;
            }
            wire->write(std::addressof(*read_point_), record_size);
            wire->flush();
            read_point_ += static_cast<std::int64_t>(record_size);
            continue;
        }
        if (released && chunk_size_ == 0) {
            return true;
        }
        if (full_) {
            if (chunk_size_ > 0) {
                if (wire->wait_room(chunk_size_)) {
                    return false;
                }
                wire->write(std::addressof(*read_point_), chunk_size_);
                read_point_ += static_cast<std::int64_t>(chunk_size_);
            }
            return true;
        }
    }
    return true;
}

bool server_wire_container_impl::resultset_wire_container_impl::annex::exhausted() {
    return full_ && (read_point_ == buffer_.cend());
}

server_wire_container_impl::resultset_wire_container_impl::resultset_wire_container_impl(tateyama::common::wire::shm_resultset_wire* resultset_wire, resultset_wires_container_impl& resultset_wires_container_impl, std::size_t datachannel_buffer_size)
    : shm_resultset_wire_(resultset_wire), envelope_(resultset_wires_container_impl), datachannel_buffer_size_(datachannel_buffer_size) {
    VLOG_LP(log_trace) << "creates a " << datachannel_buffer_size_ << "-byte buffer for " << envelope_.rsw_name_ << " in the shared memory, leaving " << envelope_.managed_shm_ptr_->get_free_memory() << " byte remaining.";
}

server_wire_container_impl::resultset_wire_container_impl::~resultset_wire_container_impl() {
    if (thread_invoked_) {
        if(writer_thread_.joinable()) {
            writer_thread_.join();
        }
    }
}

void server_wire_container_impl::resultset_wire_container_impl::operator()() {
    pthread_setname_np(pthread_self(), "ipc_resultset_worker");
    while (true) {
        {
            std::unique_lock<std::mutex> lock(mtx_queue_);

            cnd_queue_.wait(lock, [this]{ return !queue_.empty() || released_; });
            if (queue_.empty() && released_) {
                VLOG_LP(log_trace) << "exit writer annex mode because the end of the records";
                write_complete();
                break;
            }
            auto annex = queue_.front().get();
            lock.unlock();
            if (auto rv = annex->transfer(shm_resultset_wire_, released_); !rv) {
                VLOG_LP(log_trace) << "exit writer annex mode because the result set is closed by the client";
                break;
            }
        }
        {
            std::unique_lock<std::mutex> lock(mtx_queue_);

            queue_.pop();
        }
    }
    std::atomic_thread_fence(std::memory_order_acq_rel);
    thread_active_ = false;
}

void server_wire_container_impl::resultset_wire_container_impl::write(char const* data, std::size_t length) {
    current_record_size += length;
    if ((current_record_size + tateyama::common::wire::length_header::size) > datachannel_buffer_size_) {
        using namespace std::literals::string_literals;
        throw std::runtime_error("too large record size, a sum of " + std::to_string(current_record_size) + "-byte record and " + std::to_string(sizeof(tateyama::common::wire::length_header::length_type)) + "-byte header is larger than the " + std::to_string(datachannel_buffer_size_) + "-byte buffer"s);
    }
    if (!annex_mode_) {
        if (shm_resultset_wire_->check_room(length)) {
            shm_resultset_wire_->write(data, length);
            return;
        }
        VLOG_LP(log_trace) << "enter writer annex mode";
        annex_mode_ = true;
        queue_.emplace(std::make_unique<annex>(datachannel_buffer_size_));
        if (!thread_invoked_) {
            thread_active_ = true;
            writer_thread_ = std::thread(std::ref(*this));
            std::atomic_thread_fence(std::memory_order_acq_rel);
            thread_invoked_ = true;
        }
    }
    {
        std::unique_lock<std::mutex> lock(mtx_queue_);

        if (!queue_.empty()) {
            auto* current_annex = queue_.back().get();
            if (current_annex->is_room(length)) {
                current_annex->write(data, length);
                return;
            }
        }
        VLOG_LP(log_trace) << "extend annex";
        queue_.emplace(std::make_unique<annex>(datachannel_buffer_size_));
        cnd_queue_.notify_one();
        auto* current_annex = queue_.back().get();
        current_annex->write(data, length);
    }
}

void server_wire_container_impl::resultset_wire_container_impl::flush() {
    current_record_size = 0;
    if (!annex_mode_) {
        shm_resultset_wire_->flush();
        return;
    }
    {
        std::unique_lock<std::mutex> lock(mtx_queue_);

        if (!queue_.empty()) {
            auto* current_annex = queue_.back().get();
            current_annex->flush();
        }
    }
}

bool server_wire_container_impl::resultset_wire_container_impl::is_disposable() { return !thread_active_; }

void server_wire_container_impl::resultset_wire_deleter_impl(resultset_wire_container* resultset_wire) {
    delete dynamic_cast<resultset_wire_container_impl*>(resultset_wire);  // NOLINT
}

server_wire_container_impl::resultset_wires_container_impl::resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::size_t count, std::mutex& mtx_shm, std::size_t datachannel_buffer_size)
    : managed_shm_ptr_(managed_shm_ptr), rsw_name_(name), server_(true), mtx_shm_(mtx_shm), datachannel_buffer_size_(datachannel_buffer_size) {
    std::scoped_lock<std::mutex> lock(mtx_shm_);
    managed_shm_ptr_->destroy<tateyama::common::wire::shm_resultset_wires>(rsw_name_.c_str());
    try {
        shm_resultset_wires_ = managed_shm_ptr_->construct<tateyama::common::wire::shm_resultset_wires>(rsw_name_.c_str())(managed_shm_ptr_, count, datachannel_buffer_size_);
    } catch(const boost::interprocess::interprocess_exception& ex) {
        throw std::runtime_error(ex.what());
    } catch (std::exception &ex) {
        LOG_LP(ERROR) << "running out of boost managed shared memory";
        throw;
    }
}

server_wire_container_impl::resultset_wires_container_impl::resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::mutex& mtx_shm)
    : managed_shm_ptr_(managed_shm_ptr), rsw_name_(name), server_(false), mtx_shm_(mtx_shm), datachannel_buffer_size_(0) {
    shm_resultset_wires_ = managed_shm_ptr_->find<tateyama::common::wire::shm_resultset_wires>(rsw_name_.c_str()).first;
    if (shm_resultset_wires_ == nullptr) {
        throw std::runtime_error("cannot find the resultset wire");
    }
}

server_wire_container_impl::resultset_wires_container_impl::~resultset_wires_container_impl() {
    try {
        if (server_) {
            std::scoped_lock<std::mutex> lock(mtx_shm_);
            if (shm_resultset_wires_) {
                if (is_disposable() && !forced_close_) {
                    // shm_resultset_wires is a named object in the managed shared memory of the session,
                    // so it must be released by destroy<>(), not by shared_memory_object::remove()
                    managed_shm_ptr_->destroy<tateyama::common::wire::shm_resultset_wires>(rsw_name_.c_str());
                    VLOG_LP(log_trace) << "free " << datachannel_buffer_size_ << " byte " << rsw_name_ << " buffer in the shared memory, and the free space increased to " << managed_shm_ptr_->get_free_memory() << " bytes.";
                } else {
                    // a writer thread may still be writing into the buffer, so it is not safe to free it here.
                    // the buffer is reclaimed when the shared memory of the session is removed.
                    VLOG_LP(log_debug) << "skip freeing " << rsw_name_ << " buffer in the shared memory, as a writer thread is still active";
                }
            }
        }
    } catch (std::exception& e) {
        LOG_LP(WARNING) << e.what();
    }
}

tateyama::endpoint::ipc::server_wire_container::unq_p_resultset_wire_conteiner server_wire_container_impl::resultset_wires_container_impl::acquire() {
    std::scoped_lock<std::mutex> lock(mtx_shm_);
    try {
        auto rv = std::unique_ptr<resultset_wire_container_impl, resultset_wire_deleter_type>{
            new resultset_wire_container_impl{shm_resultset_wires_->acquire(), *this, datachannel_buffer_size_}, resultset_wire_deleter_impl};
        writers_++;
        return rv;
    } catch(const boost::interprocess::interprocess_exception& ex) {
        throw std::runtime_error(ex.what());
    } catch(const std::runtime_error& ex) {
        throw;
    } catch(const std::out_of_range& ex) {
        throw;
    } catch (const std::exception &ex) {
        LOG_LP(ERROR) << "unknown error in resultset_wires_container_impl::acquire: " << ex.what();
        throw;
    }
}

void server_wire_container_impl::resultset_wires_container_impl::set_eor() {
    eor_.store(true);
    notify_eor_conditional();
}

bool server_wire_container_impl::resultset_wires_container_impl::is_closed() {
    return shm_resultset_wires_->is_closed();
}

bool server_wire_container_impl::resultset_wires_container_impl::is_disposable() {
    // released_writers_ is added to by add_released_writer() in the threads of the service
    std::unique_lock<std::mutex> lock(mtx_released_writers_);
    for (auto&& e : released_writers_) {
        if (!e->is_disposable()) {
            return false;
        }
    }
    return true;
}

void server_wire_container_impl::resultset_wires_container_impl::force_close() {
    shm_resultset_wires_->set_closed();
    forced_close_ = true;
}

void server_wire_container_impl::resultset_wires_container_impl::add_released_writer(unq_p_resultset_wire_conteiner resultset_wire) {
    std::unique_lock<std::mutex> lock(mtx_released_writers_);
    released_writers_.emplace(std::move(resultset_wire));
}

void server_wire_container_impl::resultset_wires_container_impl::write_complete() {
    completed_writers_++;
    notify_eor_conditional();
}

std::string_view server_wire_container_impl::resultset_wires_container_impl::get_chunk() {
    if (wrap_around_.data()) {
        auto rv = wrap_around_;
        wrap_around_ = std::string_view();
        return rv;
    }
    if (current_wire_ == nullptr) {
        current_wire_ = active_wire();
    }
    if (current_wire_ != nullptr) {
        return current_wire_->get_chunk(current_wire_->get_bip_address(managed_shm_ptr_), wrap_around_);
    }
    return {};
}

void server_wire_container_impl::resultset_wires_container_impl::dispose(std::size_t) {
    if (current_wire_ != nullptr) {
        current_wire_->dispose(current_wire_->get_bip_address(managed_shm_ptr_));
        current_wire_ = nullptr;
        return;
    }
    std::abort();
}

bool server_wire_container_impl::resultset_wires_container_impl::is_eor() {
    return shm_resultset_wires_->is_eor();
}

void server_wire_container_impl::resultset_wires_container_impl::notify_eor_conditional() {
    if ((writers_.load() == completed_writers_.load()) && eor_.load()) {
        if (!notify_eor_.test_and_set()) {
            shm_resultset_wires_->set_eor();
        }
    }
}

tateyama::common::wire::shm_resultset_wire* server_wire_container_impl::resultset_wires_container_impl::active_wire() {
    return shm_resultset_wires_->active_wire();
}

void server_wire_container_impl::resultset_deleter_impl(resultset_wires_container* resultset) {
    delete dynamic_cast<resultset_wires_container_impl*>(resultset);  // NOLINT
}

server_wire_container_impl::garbage_collector_impl::~garbage_collector_impl() {
    std::scoped_lock<std::mutex> lock(mtx_put_);
    resultset_wires_set_.clear();
}

void server_wire_container_impl::garbage_collector_impl::put(unq_p_resultset_wires_conteiner wires) {
    std::scoped_lock<std::mutex> lock(mtx_put_);
    if (force_close_) {
        wires->force_close();
    }
    resultset_wires_set_.emplace(std::move(wires));
}

void server_wire_container_impl::garbage_collector_impl::dump() {
    if (!force_close_) {
        if (mtx_dump_.try_lock()) {
            std::scoped_lock<std::mutex> lock(mtx_put_);

            auto it = resultset_wires_set_.begin();
            while (it != resultset_wires_set_.end()) {
                if ((*it)->is_closed() && (*it)->is_disposable()) {
                    resultset_wires_set_.erase(it++);
                } else {
                    it++;
                }
            }
            mtx_dump_.unlock();
        }
    }
}

bool server_wire_container_impl::garbage_collector_impl::empty() {
    std::scoped_lock<std::mutex> lock(mtx_put_);
    return resultset_wires_set_.empty() || force_close_;
}

void server_wire_container_impl::garbage_collector_impl::force_close() {
    std::scoped_lock<std::mutex> lock(mtx_put_);
    for (const auto& e : resultset_wires_set_) {
        e->force_close();
    }
    force_close_ = true;
}

void server_wire_container_impl::wire_container_impl::initialize(tateyama::common::wire::unidirectional_message_wire* wire, char* bip_buffer) {
    wire_ = wire;
    bip_buffer_ = bip_buffer;
}

tateyama::common::wire::message_header server_wire_container_impl::wire_container_impl::peep() {
    return wire_->peep(bip_buffer_);
}

std::string_view server_wire_container_impl::wire_container_impl::payload() {
    return wire_->payload(bip_buffer_);
}

void server_wire_container_impl::wire_container_impl::read(char* to) {
    wire_->read(to, bip_buffer_);
}

std::size_t server_wire_container_impl::wire_container_impl::read_point() { return wire_->read_point(); }

void server_wire_container_impl::wire_container_impl::dispose() { wire_->dispose(); }

void server_wire_container_impl::wire_container_impl::notify() { wire_->notify(); }

void server_wire_container_impl::wire_container_impl::write(const char* from, const std::size_t len, tateyama::common::wire::message_header::index_type index) {
    wire_->write(bip_buffer_, from, tateyama::common::wire::message_header(index, len));
}

void server_wire_container_impl::response_wire_container_impl::initialize(tateyama::common::wire::unidirectional_response_wire* wire, char* bip_buffer) {
    wire_ = wire;
    bip_buffer_ = bip_buffer;
}

void server_wire_container_impl::response_wire_container_impl::write(const char* from, tateyama::common::wire::response_header header, bool blockable) {
    if (thread_active_) {
        std::scoped_lock<std::mutex> lock(thread_mtx_);
        if (thread_active_) {
            responses_.emplace(std::string(from, header.get_length()), header);
            return;
        }
    }
    {
        std::scoped_lock<std::mutex> lock(write_mtx_);
        if (blockable || wire_->is_writable(header)) {
            wire_->write(bip_buffer_, from, header);
            return;
        }
    }
    {
        std::scoped_lock<std::mutex> lock(thread_mtx_);
        responses_.emplace(std::string(from, header.get_length()), header);
        // the previous writer thread, if any, has finished (thread_active_ is false), so this join does not block long
        if (writer_thread_.joinable()) {
            writer_thread_.join();
        }
        writer_thread_ = std::thread(std::ref(*this));
        std::atomic_thread_fence(std::memory_order_acq_rel);
        thread_active_ = true;
    }
}

void server_wire_container_impl::response_wire_container_impl::operator()() {
    while (true) {
        std::string r{};
        tateyama::common::wire::response_header h{};
        {
            std::scoped_lock<std::mutex> lock(thread_mtx_);
            if (responses_.empty()) {
                thread_active_ = false;
                break;
            }

            const auto response = responses_.front();
            r = response.first;
            h = response.second;
            responses_.pop();
        }
        {
            std::scoped_lock<std::mutex> lock(write_mtx_);
            wire_->write(bip_buffer_, r.data(), h);
        }
    }
}

void server_wire_container_impl::response_wire_container_impl::notify_shutdown() {
    wire_->notify_shutdown();
}

server_wire_container_impl::response_wire_container_impl::~response_wire_container_impl() {
    // the writer thread uses this object, so wait for it to finish before destruction
    if (writer_thread_.joinable()) {
        if (thread_active_ && wire_ != nullptr) {
            wire_->force_close();  // the session is over; wake up the writer waiting for room in the wire
        }
        writer_thread_.join();
    }
}

void server_wire_container_impl::response_wire_container_impl::force_close() {  // in case of the client timeout of keep alive
    wire_->force_close();
}

tateyama::common::wire::response_header server_wire_container_impl::response_wire_container_impl::await() {
    return wire_->await(bip_buffer_);
}

tateyama::common::wire::response_header::length_type server_wire_container_impl::response_wire_container_impl::get_length() const {
    return wire_->get_length();
}

tateyama::common::wire::response_header::index_type server_wire_container_impl::response_wire_container_impl::get_idx() const {
    return wire_->get_idx();
}

tateyama::common::wire::response_header::msg_type server_wire_container_impl::response_wire_container_impl::get_type() const {
    return wire_->get_type();
}

void server_wire_container_impl::response_wire_container_impl::read(char* to) {
    wire_->read(to, bip_buffer_);
}

void server_wire_container_impl::response_wire_container_impl::close() {
    wire_->close();
}

server_wire_container_impl::server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers, std::function<void(void)> clean_up)
    : name_(name), garbage_collector_impl_(std::make_unique<garbage_collector_impl>()), datachannel_buffer_size_(datachannel_buffer_size), clean_up_(std::move(clean_up)) {
    boost::interprocess::shared_memory_object::remove(name_.c_str());
    try {
        boost::interprocess::permissions unrestricted_permissions;
        unrestricted_permissions.set_unrestricted();

        std::size_t shared_memory_size = proportional_memory_size(datachannel_buffer_size_, max_datachannel_buffers);
        managed_shared_memory_ =
            std::make_unique<boost::interprocess::managed_shared_memory>(boost::interprocess::create_only, name_.c_str(), shared_memory_size, nullptr, unrestricted_permissions);
        auto req_wire = managed_shared_memory_->construct<tateyama::common::wire::unidirectional_message_wire>(tateyama::common::wire::request_wire_name)(managed_shared_memory_.get(), request_buffer_size);
        auto res_wire = managed_shared_memory_->construct<tateyama::common::wire::unidirectional_response_wire>(tateyama::common::wire::response_wire_name)(managed_shared_memory_.get(), response_buffer_size);
        status_provider_ = managed_shared_memory_->construct<tateyama::common::wire::status_provider>(tateyama::common::wire::status_provider_name)(managed_shared_memory_.get(), mutex_file);

        request_wire_.initialize(req_wire, req_wire->get_bip_address(managed_shared_memory_.get()));
        response_wire_.initialize(res_wire, res_wire->get_bip_address(managed_shared_memory_.get()));
        VLOG_LP(log_trace) << "create " << shared_memory_size << " byte of shred memory for the session, free space remaining is " << managed_shared_memory_->get_free_memory() << " byte.";
    } catch(const boost::interprocess::interprocess_exception& ex) {
        std::stringstream ss{};
        ss << "failed to allocate shared memory for IPC endpoint due to /dev/shm/" << name_.c_str() << " creation failure, reason: " << ex.what();
        throw std::runtime_error(ss.str());
    } catch (const std::exception &ex) {
        std::stringstream ss{};
        ss << "failed to allocate shared memory for IPC endpoint due to /dev/shm/" << name_.c_str() << " creation failure, reason: " << ex.what();
        throw std::runtime_error(ss.str());
    }
}

server_wire_container_impl::server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers)
    : server_wire_container_impl(name, mutex_file, datachannel_buffer_size, max_datachannel_buffers, [](){}) {}

server_wire_container_impl::~server_wire_container_impl() {
    boost::interprocess::shared_memory_object::remove(name_.c_str());
    clean_up_();
}

tateyama::endpoint::ipc::server_wire_container::wire_container* server_wire_container_impl::get_request_wire() { return &request_wire_; }

tateyama::endpoint::ipc::server_wire_container::response_wire_container& server_wire_container_impl::get_response_wire() { return response_wire_; }

tateyama::endpoint::ipc::server_wire_container::unq_p_resultset_wires_conteiner server_wire_container_impl::create_resultset_wires(std::string_view name, std::size_t count) {
    try {
        return std::unique_ptr<resultset_wires_container_impl, resultset_deleter_type>{
            new resultset_wires_container_impl{managed_shared_memory_.get(), name, count, mtx_shm_, datachannel_buffer_size_}, resultset_deleter_impl};
    }
    catch(const boost::interprocess::interprocess_exception& ex) {
        LOG_LP(ERROR) << "running out of boost managed shared memory";
        throw std::runtime_error(ex.what());
    }
}

tateyama::endpoint::ipc::server_wire_container::garbage_collector* server_wire_container_impl::get_garbage_collector() {
    return garbage_collector_impl_.get();
}

std::size_t server_wire_container_impl::proportional_memory_size(std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers) {
    return (datachannel_buffer_size + data_channel_overhead) * max_datachannel_buffers + (request_buffer_size + response_buffer_size) + total_overhead;
}

void server_wire_container_impl::force_close() {
    response_wire_.force_close();
    garbage_collector_impl_->force_close();
}

std::unique_ptr<server_wire_container_impl::resultset_wires_container_impl> server_wire_container_impl::create_resultset_wires_for_client(std::string_view name) {
    return std::make_unique<resultset_wires_container_impl>(managed_shared_memory_.get(), name, mtx_shm_);
}

void server_wire_container_impl::resultset_wire_container_impl::release(unq_p_resultset_wire_conteiner resultset_wire_conteiner) {
    envelope_.add_released_writer(std::move(resultset_wire_conteiner));
    if (thread_invoked_) {
        std::unique_lock<std::mutex> lock(mtx_queue_);

        released_ = true;
        cnd_queue_.notify_one();
        if (!queue_.empty()) {
            auto* current_annex = queue_.back().get();
            current_annex->notify();
        }
    } else {
        envelope_.write_complete();
    }
}

void server_wire_container_impl::resultset_wire_container_impl::write_complete() {
    envelope_.write_complete();
}

connection_container::connection_container(std::string_view name, std::size_t threads, std::size_t admin_sessions)
    : name_(name) {
    boost::interprocess::shared_memory_object::remove(name_.c_str());
    try {
        boost::interprocess::permissions  unrestricted_permissions;
        unrestricted_permissions.set_unrestricted();

        managed_shared_memory_ =
            std::make_unique<boost::interprocess::managed_shared_memory>(boost::interprocess::create_only, name_.c_str(), fixed_memory_size(threads + admin_sessions), nullptr, unrestricted_permissions);
        managed_shared_memory_->destroy<tateyama::common::wire::connection_queue>(tateyama::common::wire::connection_queue::name);
        connection_queue_ = managed_shared_memory_->construct<tateyama::common::wire::connection_queue>(tateyama::common::wire::connection_queue::name)(threads, managed_shared_memory_->get_segment_manager(), static_cast<std::uint8_t>(admin_sessions));
    }
    catch(const boost::interprocess::interprocess_exception& ex) {
        using namespace std::literals::string_view_literals;

        std::stringstream ss{};
        ss << "cannot create a database connection outlet named "sv << name << ", probably another server is running using the same database name"sv;
        throw std::runtime_error(ss.str());
    }
}

connection_container::~connection_container() {
    boost::interprocess::shared_memory_object::remove(name_.c_str());
}

tateyama::common::wire::connection_queue& connection_container::get_connection_queue() {
    return *connection_queue_;
}

std::size_t connection_container::pending_requests() const {
    return connection_queue_->pending_requests();
}

std::size_t connection_container::session_id_accepted() const {
    return connection_queue_->session_id_accepted();
}

std::size_t connection_container::fixed_memory_size(std::size_t n) {
    std::size_t size = initial_size + (n * per_size); // exact size
    size += initial_size / 2;                         // a little bit of leeway
    return ((size / 4096) + 1) * 4096;                // round up to the page size
}

}  // namespace tateyama::endpoint::ipc::bootstrap
