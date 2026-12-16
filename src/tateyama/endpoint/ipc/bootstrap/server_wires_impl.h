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
#pragma once

#include <set>
#include <mutex>
#include <condition_variable>
#include <string>
#include <queue>
#include <thread>
#include <sstream>
#include <string_view>
#include <functional>

#include <boost/version.hpp>

#include <glog/logging.h>
#include <tateyama/logging.h>

#include "tateyama/endpoint/ipc/wire.h"
#include "tateyama/endpoint/ipc/server_wires.h"

namespace tateyama::endpoint::ipc::bootstrap {

class server_wire_container_impl : public server_wire_container
{
    static constexpr std::size_t request_buffer_size = (1<<12);   //  4K bytes NOLINT
    static constexpr std::size_t response_buffer_size = (1<<13);  //  8K bytes NOLINT
    static constexpr std::size_t data_channel_overhead = 7700;   //  by experiment NOLINT
#if BOOST_VERSION < 108600
    static constexpr std::size_t total_overhead = (1<<14);   //  16K bytes by experiment NOLINT
#else
    static constexpr std::size_t total_overhead = ((1<<14) + (1<<16));   //  16K + 64K bytes to avoid new boost bug NOLINT
#endif

public:
    class resultset_wires_container_impl;

    // resultset_wire_container
    class resultset_wire_container_impl : public resultset_wire_container {
        class annex {
        public:
            /**
             * @brief create an annex buffer that holds records the shared-memory resultset wire has no room for
             * @param size the capacity reserved for the buffer, in bytes
             */
            explicit annex(std::size_t size) {
                buffer_.reserve(size);
                read_point_ = buffer_.cbegin();
            }

            /**
             * @brief check whether this annex has room for additional data
             * @details if there is no room, marks this annex as full and wakes up the thread waiting in transfer().
             * @param length the length of the data to be written
             * @return true if the data of length can be written into this annex, otherwise false
             */
            bool is_room(std::size_t length);

            // There is an assumption that write() and flush() are not executed simultaneously
            /**
             * @brief append data to the record being written in this annex
             * @details the caller must check the room by is_room() beforehand; the record is not made visible to transfer() until flush().
             * @param data the pointer to the data to be written
             * @param length the length of the data
             */
            void write(char const* data, std::size_t length) {
                buffer_.insert(write_pos_ + chunk_size_, data, length);
                chunk_size_ += length;
            }

            /**
             * @brief mark the end of the record being written and notify transfer() of its arrival
             */
            void flush();

            /**
             * @brief wake up the thread waiting for record arrival in transfer()
             */
            void notify() {
                std::unique_lock<std::mutex> lock(mtx_chunks_);
                cnd_chunks_.notify_one();
            }

            /**
             * @brief transfer the records stored in this annex into the resultset wire in the shared memory
             * @details blocks until a record arrives, this annex becomes full or the writer is released, and blocks while the wire has no room.
             * @param wire the resultset wire in the shared memory to which the records are transferred
             * @param released the flag that becomes true when the writer has been released
             * @return true if the transfer of this annex has finished, false if the wire has been closed by the client
             */

            bool transfer(tateyama::common::wire::shm_resultset_wire* wire, const std::atomic_bool& released);
            /**
             * @brief check whether this annex is full and all of its data has been transferred
             * @return true if this annex is full and all of its data has been transferred
             */

            bool exhausted() {
                return full_ && (read_point_ == buffer_.cend());
            }

        private:
            std::string buffer_{};
            std::string::const_iterator read_point_{};
            std::queue<std::size_t> chunks_{};
            std::size_t write_pos_{};
            std::size_t chunk_size_{};
            bool full_{};

            mutable std::mutex mtx_chunks_{};
            mutable std::condition_variable cnd_chunks_{};
        };

    public:
        /**
         * @brief create a writer for a resultset wire in the shared memory
         * @param resultset_wire the resultset wire in the shared memory to write records into
         * @param resultset_wires_container_impl the resultset wires container that this writer belongs to
         * @param datachannel_buffer_size the size of the data channel buffer, which limits the size of a record
         */
        resultset_wire_container_impl(tateyama::common::wire::shm_resultset_wire* resultset_wire, resultset_wires_container_impl& resultset_wires_container_impl, std::size_t datachannel_buffer_size)
            : shm_resultset_wire_(resultset_wire), envelope_(resultset_wires_container_impl), datachannel_buffer_size_(datachannel_buffer_size) {
            VLOG_LP(log_trace) << "creates a " << datachannel_buffer_size_ << "-byte buffer for " << envelope_.rsw_name_ << " in the shared memory, leaving " << envelope_.managed_shm_ptr_->get_free_memory() << " byte remaining.";
        }
        ~resultset_wire_container_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        resultset_wire_container_impl(resultset_wire_container_impl const&) = delete;
        resultset_wire_container_impl(resultset_wire_container_impl&&) = delete;
        resultset_wire_container_impl& operator = (resultset_wire_container_impl const&) = delete;
        resultset_wire_container_impl& operator = (resultset_wire_container_impl&&) = delete;

        /**
         * @brief the body of the writer thread used in the annex mode
         * @details transfers the annexes in the queue to the resultset wire one by one; when all annexes have been transferred after release(),
         * notifies the resultset wires container of the write completion. Exits without that notification when the wire is closed by the client.
         */
        void operator()();

        void write(char const* data, std::size_t length) override;
        void flush() override;
        void release(unq_p_resultset_wire_conteiner resultset_wire) override;
        [[nodiscard]] bool is_disposable() override {
            return !thread_active_;
        }

    private:
        tateyama::common::wire::shm_resultset_wire* shm_resultset_wire_;
        resultset_wires_container_impl &envelope_;

        std::queue<std::unique_ptr<annex>> queue_{};
        std::thread writer_thread_{};
        bool annex_mode_{};
        std::atomic_bool thread_invoked_{};
        std::atomic_bool thread_active_{};
        std::atomic_bool released_{};  // set under mtx_queue_, and read by transfer() under the mutex of the annex

        mutable std::mutex mtx_queue_{};
        mutable std::condition_variable cnd_queue_{};

        std::size_t datachannel_buffer_size_;
        std::size_t current_record_size{};

        void write_complete() {
            envelope_.write_complete();
        }
    };

    /**
     * @brief the deleter of resultset_wire_container_impl, used by unq_p_resultset_wire_conteiner
     * @param resultset_wire the object to be deleted
     */
    static void resultset_wire_deleter_impl(resultset_wire_container* resultset_wire) {
        delete dynamic_cast<resultset_wire_container_impl*>(resultset_wire);  // NOLINT
    }

    // resultset_wires_container
    class resultset_wires_container_impl : public resultset_wires_container {
    public:
        //   for server
        /**
         * @brief create a resultset wires container for server, constructing the resultset wires in the shared memory
         * @details an existing object of the same name in the shared memory is destroyed beforehand.
         * @param managed_shm_ptr the managed shared memory of the session
         * @param name the name of the resultset wires
         * @param count the number of the resultset wires
         * @param mtx_shm the mutex that serializes the operations of the managed shared memory
         * @param datachannel_buffer_size the size of the buffer of each resultset wire
         * @throws std::runtime_error if the resultset wires cannot be constructed in the shared memory
         */
        resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::size_t count, std::mutex& mtx_shm, std::size_t datachannel_buffer_size);

        //  constructor for client
        /**
         * @brief create a resultset wires container for client, attaching to the resultset wires already created in the shared memory
         * @param managed_shm_ptr the managed shared memory of the session
         * @param name the name of the resultset wires
         * @param mtx_shm the mutex that serializes the operations of the managed shared memory
         * @throws std::runtime_error if the resultset wires of the name are not found
         */
        resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::mutex& mtx_shm);

        ~resultset_wires_container_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        resultset_wires_container_impl(resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl(resultset_wires_container_impl&&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl&&) = delete;

        unq_p_resultset_wire_conteiner acquire() override;

        void set_eor() override {
            eor_.store(true);
            notify_eor_conditional();
        }

        [[nodiscard]] bool is_closed() override {
            return shm_resultset_wires_->is_closed();
        }

        [[nodiscard]] bool is_disposable() override;
        // in case of the client timeout of keep alive and/or cancel request.
        // the buffer is not freed here, as writer threads may still be using it;
        // it is freed by the destructor, invoked by garbage_collector::dump() once the writers become disposable.
        // shm_resultset_wires_ must be kept valid here, as is_closed(), acquire() and notify_eor_conditional()
        // may still be called by other threads after force_close().

        void force_close() override {
            shm_resultset_wires_->set_closed();
            forced_close_ = true;
        }

        /**
         * @brief take over the ownership of a released writer
         * @param resultset_wire the unique pointer of the released writer
         */
        void add_released_writer(unq_p_resultset_wire_conteiner resultset_wire) {
            std::unique_lock<std::mutex> lock(mtx_released_writers_);
            released_writers_.emplace(std::move(resultset_wire));
        }

        /**
         * @brief notify that a writer has completed writing, which may trigger the notification of the end of the result set
         */
        void write_complete() {
            completed_writers_++;
            notify_eor_conditional();
        }

        // for client
        /**
         * @brief provide the current chunk of a record, used by client
         * @details waits for a record arrival if there is no current wire; a record wrapping around the ring buffer is returned in two chunks by two calls.
         * @return the current chunk, or an empty view if the end of the result set has been reached without any record
         * @throws std::runtime_error if no record arrives within the watch interval
         */
        std::string_view get_chunk();

        /**
         * @brief dispose of the current record that has been read, used by client
         * @details the argument is not used. Calls std::abort() if there is no current wire.
         */
        void dispose(std::size_t);

        /**
         * @brief check whether the server has marked the end of the result set, used by client
         * @return true if the end of the result set has been marked
         */
        bool is_eor() {
            return shm_resultset_wires_->is_eor();
        }

    private:
        boost::interprocess::managed_shared_memory* managed_shm_ptr_;
        std::string rsw_name_;
        tateyama::common::wire::shm_resultset_wires* shm_resultset_wires_{};
        bool server_;
        std::mutex& mtx_shm_;
        std::size_t datachannel_buffer_size_;

        std::set<unq_p_resultset_wire_conteiner> released_writers_{};
        std::atomic_ulong writers_{};
        std::atomic_ulong completed_writers_{};
        std::atomic_bool eor_{};
        std::atomic_flag notify_eor_{};
        bool forced_close_{};
        mutable std::mutex mtx_released_writers_{};
        
        friend class resultset_wire_container_impl;

        void notify_eor_conditional();

        //   for client
        std::string_view wrap_around_{};
        tateyama::common::wire::shm_resultset_wire* current_wire_{};

        tateyama::common::wire::shm_resultset_wire* active_wire() {
            return shm_resultset_wires_->active_wire();
        }
    };
    /**
     * @brief the deleter of resultset_wires_container_impl, used by unq_p_resultset_wires_conteiner
     * @param resultset the object to be deleted
     */
    static void resultset_deleter_impl(resultset_wires_container* resultset) {
        delete dynamic_cast<resultset_wires_container_impl*>(resultset);  // NOLINT
    }

    class garbage_collector_impl : public garbage_collector
    {
    public:
        /**
         * @brief create an empty garbage collector of resultset wires
         */
        garbage_collector_impl() = default;
        ~garbage_collector_impl() override {
            std::scoped_lock<std::mutex> lock(mtx_put_);
            resultset_wires_set_.clear();
        }

        /**
         * @brief Copy and move constructers are delete.
         */
        garbage_collector_impl(garbage_collector_impl const&) = delete;
        garbage_collector_impl(garbage_collector_impl&&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl const&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl&&) = delete;

        void put(unq_p_resultset_wires_conteiner wires) override;
        void dump() override;
        bool empty() override {
            std::scoped_lock<std::mutex> lock(mtx_put_);
            return resultset_wires_set_.empty() || force_close_;
        }
        // in case of the client timeout of keep alive.
        // the elements are not erased here (erasing them while iterating the set is undefined behavior);
        // they are destroyed together with this object when the session ends.
        void force_close() override;

    private:
        std::set<unq_p_resultset_wires_conteiner> resultset_wires_set_{};
        bool force_close_{};
        mutable std::mutex mtx_put_{};
        mutable std::mutex mtx_dump_{};
    };


    class wire_container_impl : public wire_container {
    public:
        /**
         * @brief create an empty request wire container, which becomes usable after initialize()
         */
        wire_container_impl() = default;
        ~wire_container_impl() override = default;
        wire_container_impl(wire_container_impl const&) = delete;
        wire_container_impl(wire_container_impl&&) = delete;
        wire_container_impl& operator = (wire_container_impl const&) = delete;
        wire_container_impl& operator = (wire_container_impl&&) = delete;

        /**
         * @brief set the request wire in the shared memory and its buffer address
         * @param wire the request wire in the shared memory
         * @param bip_buffer the address of the buffer of the request wire
         */
        void initialize(tateyama::common::wire::unidirectional_message_wire* wire, char* bip_buffer) {
            wire_ = wire;
            bip_buffer_ = bip_buffer;
        }
        /**
         * @brief wait for a request message to arrive and return its header
         * @return the header of the request message, or a dummy header whose index is message_header::terminate_request for a termination request
         * @throws std::runtime_error if no request arrives within the watch interval, or if notify() has been called
         */

        tateyama::common::wire::message_header peep() {
            return wire_->peep(bip_buffer_);
        }

        std::string_view payload() override {
            return wire_->payload(bip_buffer_);
        }

        void read(char* to) override {
            wire_->read(to, bip_buffer_);
        }

        std::size_t read_point() override {
            return wire_->read_point();
        }

        void dispose() override {
            wire_->dispose();
        }

        void notify() override {
            wire_->notify();
        }

        // for mainly client, except for terminate request from server
        /**
         * @brief write a request message into the request wire
         * @details blocks while the wire has no room, and does nothing after the wire is closed.
         * @param from the payload of the request message
         * @param len the length of the payload
         * @param index the slot index of the request message
         */
        void write(const char* from, std::size_t len, tateyama::common::wire::message_header::index_type index) {
            wire_->write(bip_buffer_, from, tateyama::common::wire::message_header(index, len));
        }

    private:
        tateyama::common::wire::unidirectional_message_wire* wire_{};
        char* bip_buffer_{};
    };

    class response_wire_container_impl : public response_wire_container {
    public:
        /**
         * @brief create an empty response wire container, which becomes usable after initialize()
         */
        response_wire_container_impl() = default;
        ~response_wire_container_impl() override = default;
        response_wire_container_impl(response_wire_container_impl const&) = delete;
        response_wire_container_impl(response_wire_container_impl&&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl const&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl&&) = delete;

        /**
         * @brief set the response wire in the shared memory and its buffer address
         * @param wire the response wire in the shared memory
         * @param bip_buffer the address of the buffer of the response wire
         */
        void initialize(tateyama::common::wire::unidirectional_response_wire* wire, char* bip_buffer) {
            wire_ = wire;
            bip_buffer_ = bip_buffer;
        }

        void write(const char* from, tateyama::common::wire::response_header header, bool blockable) override;
        /**
         * @brief the body of the writer thread, which writes the queued responses into the response wire until the queue becomes empty
         */
        void operator()();

        void notify_shutdown() override {
            wire_->notify_shutdown();
        }

        /**
         * @brief close the response wire in case of the client timeout of keep alive, waking up the writer waiting for room
         */
        void force_close() {  // in case of the client timeout of keep alive
            wire_->force_close();
        }

        // for client
        /**
         * @brief wait for a response to arrive and return its header, used by client
         * @return the header of the response, or a header filled with 0 if the wire has been closed or shut down
         * @throws std::runtime_error if no response arrives within the watch interval
         */
        tateyama::common::wire::response_header await() {
            return wire_->await(bip_buffer_);
        }

        /**
         * @brief return the length of the response received by await(), used by client
         * @return the length of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::length_type get_length() const {
            return wire_->get_length();
        }

        /**
         * @brief return the slot index of the response received by await(), used by client
         * @return the slot index of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::index_type get_idx() const {
            return wire_->get_idx();
        }

        /**
         * @brief return the message type of the response received by await(), used by client
         * @return the message type of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::msg_type get_type() const {
            return wire_->get_type();
        }

        /**
         * @brief read the payload of the response received by await() and pop it from the wire, used by client
         * @param to the destination of the payload
         */
        void read(char* to) {
            wire_->read(to, bip_buffer_);
        }

        /**
         * @brief close the response wire, used by client
         */
        void close() {
            wire_->close();
        }

    private:
        tateyama::common::wire::unidirectional_response_wire* wire_{};
        char* bip_buffer_{};
        mutable std::mutex write_mtx_{};
        mutable std::mutex thread_mtx_{};
        std::thread writer_thread_{};
        std::queue<std::pair<std::string, tateyama::common::wire::response_header>> responses_{};
        std::atomic_bool thread_active_{};
    };

    /**
     * @brief create the shared memory of the session and the request wire, response wire and status provider in it
     * @details an existing shared memory of the same name is removed beforehand.
     * @param name the name of the shared memory
     * @param mutex_file the file path given to the status provider
     * @param datachannel_buffer_size the size of the buffer of each resultset wire
     * @param max_datachannel_buffers the maximum number of resultset wire buffers, used to determine the size of the shared memory
     * @param clean_up the function called by the destructor
     * @throws std::runtime_error if the shared memory cannot be created
     */
    server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers, std::function<void(void)> clean_up);
    /**
     * @brief create the shared memory of the session, with a clean-up function that does nothing; for tests
     * @param name the name of the shared memory
     * @param mutex_file the file path given to the status provider
     * @param datachannel_buffer_size the size of the buffer of each resultset wire
     * @param max_datachannel_buffers the maximum number of resultset wire buffers, used to determine the size of the shared memory
     * @throws std::runtime_error if the shared memory cannot be created
     */
    server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers)
        : server_wire_container_impl(name, mutex_file, datachannel_buffer_size, max_datachannel_buffers, [](){}) {}  // for tests

    /**
     * @brief Copy and move constructers are deleted.
     */
    server_wire_container_impl(server_wire_container_impl const&) = delete;
    server_wire_container_impl(server_wire_container_impl&&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl const&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl&&) = delete;

    ~server_wire_container_impl() override {
        boost::interprocess::shared_memory_object::remove(name_.c_str());
        clean_up_();
    }

    wire_container* get_request_wire() override {
        return &request_wire_;
    }

    response_wire_container& get_response_wire() override {
        return response_wire_;
    }

    unq_p_resultset_wires_conteiner create_resultset_wires(std::string_view name, std::size_t count) override;
    garbage_collector* get_garbage_collector() override {
        return garbage_collector_impl_.get();
    }

    /**
     * @brief calculate the size of the shared memory for a session
     * @param datachannel_buffer_size the size of the buffer of each resultset wire
     * @param max_datachannel_buffers the maximum number of resultset wire buffers
     * @return the size of the shared memory in bytes
     */
    static std::size_t proportional_memory_size(std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers) {
        return (datachannel_buffer_size + data_channel_overhead) * max_datachannel_buffers + (request_buffer_size + response_buffer_size) + total_overhead;
    }

    void force_close() override {
        response_wire_.force_close();
        garbage_collector_impl_->force_close();
    }

    // for client
    /**
     * @brief create a resultset wires container for client, attaching to the resultset wires of the name
     * @param name the name of the resultset wires
     * @return the unique pointer of the resultset wires container
     * @throws std::runtime_error if the resultset wires of the name are not found
     */
    std::unique_ptr<resultset_wires_container_impl> create_resultset_wires_for_client(std::string_view name) {
        return std::make_unique<resultset_wires_container_impl>(managed_shared_memory_.get(), name, mtx_shm_);
    }

private:
    std::string name_;
    std::unique_ptr<boost::interprocess::managed_shared_memory> managed_shared_memory_{};
    wire_container_impl request_wire_{};
    response_wire_container_impl response_wire_{};
    tateyama::common::wire::status_provider* status_provider_{};
    mutable std::mutex mtx_shm_{};
    std::unique_ptr<garbage_collector_impl> garbage_collector_impl_;

    std::size_t datachannel_buffer_size_;
    const std::function<void(void)> clean_up_;
};


class connection_container
{
public:
    /**
     * @brief create the shared memory for the connection and the connection queue in it
     * @details an existing shared memory of the same name is removed beforehand.
     * @param name the name of the shared memory
     * @param threads the number of sessions for ordinary connections
     * @param admin_sessions the number of sessions reserved for admin connections
     * @throws std::runtime_error if the shared memory cannot be created, e.g. another server is using the same name
     */
    explicit connection_container(std::string_view name, std::size_t threads, std::size_t admin_sessions);

    /**
     * @brief Copy and move constructers are deleted.
     */
    connection_container(connection_container const&) = delete;
    connection_container(connection_container&&) = delete;
    connection_container& operator = (connection_container const&) = delete;
    connection_container& operator = (connection_container&&) = delete;

    /**
     * @brief destruct the object, removing the shared memory for the connection
     */
    ~connection_container() {
        boost::interprocess::shared_memory_object::remove(name_.c_str());
    }

    /**
     * @brief return the connection queue
     * @return the reference to the connection queue in the shared memory
     */
    tateyama::common::wire::connection_queue& get_connection_queue() {
        return *connection_queue_;
    }

    // for diagnostic
    /**
     * @brief return the number of connection requests in the queue that have been neither accepted nor rejected
     * @return the number of pending connection requests
     */
    [[nodiscard]] std::size_t pending_requests() const {
        return connection_queue_->pending_requests();
    }

    /**
     * @brief return the last session id issued by the connection queue, which is counted up for each connection request listened
     * @return the last session id issued
     */
    [[nodiscard]] std::size_t session_id_accepted() const {
        return connection_queue_->session_id_accepted();
    }

    /**
     * @brief calculate the size of the shared memory for the connection, rounded up to the page size
     * @param n the number of sessions
     * @return the size of the shared memory in bytes
     */
    static std::size_t fixed_memory_size(std::size_t n) {
        std::size_t size = initial_size + (n * per_size); // exact size
        size += initial_size / 2;                         // a little bit of leeway
        return ((size / 4096) + 1) * 4096;                // round up to the page size
    }

private:
    std::string name_;
    std::unique_ptr<boost::interprocess::managed_shared_memory> managed_shared_memory_{};
    tateyama::common::wire::connection_queue* connection_queue_;

    static constexpr std::size_t initial_size = 720;      // obtained by experiment
    static constexpr std::size_t per_size = 112;          // obtained by experiment
};

};  // namespace tateyama::common::wire
