/*
 * Copyright 2018-2026 Project Tsurugi.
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

bool server_wire_container_impl::resultset_wire_container_impl::annex::is_room(std::size_t length) {
    std::unique_lock<std::mutex> lock(mtx_chunks_);
    if (buffer_.capacity() < (write_pos_ + chunk_size_ + length)) {
        full_ = true;
        cnd_chunks_.notify_one();
        return false;
    }
    return true;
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

void server_wire_container_impl::resultset_wires_container_impl::notify_eor_conditional() {
    if ((writers_.load() == completed_writers_.load()) && eor_.load()) {
        if (!notify_eor_.test_and_set()) {
            shm_resultset_wires_->set_eor();
        }
    }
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

void server_wire_container_impl::garbage_collector_impl::force_close() {
    std::scoped_lock<std::mutex> lock(mtx_put_);
    for (const auto& e : resultset_wires_set_) {
        e->force_close();
    }
    force_close_ = true;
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
        writer_thread_ = std::thread(std::ref(*this));
        writer_thread_.detach();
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

}  // namespace tateyama::endpoint::ipc::bootstrap
