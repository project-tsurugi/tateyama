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
            explicit annex(std::size_t size);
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
            void write(char const* data, std::size_t length);
            /**
             * @brief mark the end of the record being written and notify transfer() of its arrival
             */
            void flush();
            /**
             * @brief wake up the thread waiting for record arrival in transfer()
             */
            void notify();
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
            bool exhausted();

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
        resultset_wire_container_impl(tateyama::common::wire::shm_resultset_wire* resultset_wire, resultset_wires_container_impl& resultset_wires_container_impl, std::size_t datachannel_buffer_size);
        /**
         * @brief destruct the object, joining the writer thread if it has been invoked
         */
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
        /**
         * @brief write a part of the record
         * @details writes directly into the resultset wire in the shared memory while it has room; otherwise enters the annex mode,
         * where the data is stored in annex buffers and transferred to the wire by the writer thread.
         * @param data the pointer to the data to be written
         * @param length the length of the data
         * @throws std::runtime_error if the record including its length header gets larger than the data channel buffer size
         */
        void write(char const* data, std::size_t length) override;
        /**
         * @brief mark the end of the record, making it available to the client (via the writer thread in the annex mode)
         */
        void flush() override;
        /**
         * @brief release this writer
         * @details hands over the ownership to the resultset wires container; if the writer thread has been invoked, notifies it of the release,
         * otherwise notifies the resultset wires container of the write completion immediately.
         * @param resultset_wire the unique pointer that owns this object
         */
        void release(unq_p_resultset_wire_conteiner resultset_wire) override;
        /**
         * @brief check whether this writer can be disposed of
         * @return true if the writer thread is not active
         */
        [[nodiscard]] bool is_disposable() override;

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

        void write_complete();
    };
    /**
     * @brief the deleter of resultset_wire_container_impl, used by unq_p_resultset_wire_conteiner
     * @param resultset_wire the object to be deleted
     */
    static void resultset_wire_deleter_impl(resultset_wire_container* resultset_wire);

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
        /**
         * @brief destruct the object
         * @details for server, destroys the resultset wires in the shared memory if all released writers are disposable and force_close() has not been called;
         * otherwise leaves them, which are reclaimed when the shared memory of the session is removed.
         */
        ~resultset_wires_container_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        resultset_wires_container_impl(resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl(resultset_wires_container_impl&&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl&&) = delete;

        /**
         * @brief acquire a writer that writes records into one of the resultset wires
         * @return the unique pointer of the acquired writer
         * @throws std::runtime_error if a resultset wire cannot be acquired, e.g. no shared memory for its buffer
         */
        unq_p_resultset_wire_conteiner acquire() override;

        /**
         * @brief mark the end of the result set
         * @details the end of the result set is notified to the client once all acquired writers have completed writing.
         */
        void set_eor() override;
        /**
         * @brief check whether the resultset wires have been closed by the client (or by force_close())
         * @return true if the resultset wires have been closed
         */
        [[nodiscard]] bool is_closed() override;
        /**
         * @brief check whether all released writers can be disposed of
         * @return true if no writer thread of the released writers is active
         */
        [[nodiscard]] bool is_disposable() override;
        // in case of the client timeout of keep alive and/or cancel request.
        // the buffer is not freed here, as writer threads may still be using it;
        // it is freed by the destructor, invoked by garbage_collector::dump() once the writers become disposable.
        // shm_resultset_wires_ must be kept valid here, as is_closed(), acquire() and notify_eor_conditional()
        // may still be called by other threads after force_close().
        /**
         * @brief close the resultset wires forcibly, waking up the writers waiting for room in the wires
         */
        void force_close() override;

        /**
         * @brief take over the ownership of a released writer
         * @param resultset_wire the unique pointer of the released writer
         */
        void add_released_writer(unq_p_resultset_wire_conteiner resultset_wire);
        /**
         * @brief notify that a writer has completed writing, which may trigger the notification of the end of the result set
         */
        void write_complete();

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
        bool is_eor();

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

        tateyama::common::wire::shm_resultset_wire* active_wire();
    };
    /**
     * @brief the deleter of resultset_wires_container_impl, used by unq_p_resultset_wires_conteiner
     * @param resultset the object to be deleted
     */
    static void resultset_deleter_impl(resultset_wires_container* resultset);

    class garbage_collector_impl : public garbage_collector
    {
    public:
        /**
         * @brief create an empty garbage collector of resultset wires
         */
        garbage_collector_impl() = default;
        /**
         * @brief destruct the object, destroying all resultset wires containers held
         */
        ~garbage_collector_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        garbage_collector_impl(garbage_collector_impl const&) = delete;
        garbage_collector_impl(garbage_collector_impl&&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl const&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl&&) = delete;

        /**
         * @brief hold a resultset wires container until it can be disposed of
         * @details the container is closed forcibly if force_close() has been called.
         * @param wires the resultset wires container
         */
        void put(unq_p_resultset_wires_conteiner wires) override;
        /**
         * @brief destroy the resultset wires containers that have been closed and whose writers are disposable
         * @details does nothing after force_close(), or when another thread is executing dump().
         */
        void dump() override;
        /**
         * @brief check whether the garbage collector holds no resultset wires container
         * @return true if no resultset wires container is held or force_close() has been called
         */
        bool empty() override;
        // in case of the client timeout of keep alive.
        // the elements are not erased here (erasing them while iterating the set is undefined behavior);
        // they are destroyed together with this object when the session ends.
        /**
         * @brief close all resultset wires containers held forcibly, and those put later
         */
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
        /**
         * @brief destruct the object; the request wire in the shared memory is not released here
         */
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
        void initialize(tateyama::common::wire::unidirectional_message_wire* wire, char* bip_buffer);
        /**
         * @brief wait for a request message to arrive and return its header
         * @return the header of the request message, or a dummy header whose index is message_header::terminate_request for a termination request
         * @throws std::runtime_error if no request arrives within the watch interval, or if notify() has been called
         */
        tateyama::common::wire::message_header peep();
        /**
         * @brief provide the view of the payload of the current request message
         * @details a message wrapping around the ring buffer is copied into a buffer owned by the wire.
         * @return the payload of the current request message
         */
        std::string_view payload() override;
        /**
         * @brief read the payload of the current request message and pop it from the wire
         * @param to the destination of the payload
         */
        void read(char* to) override;
        /**
         * @brief return the current read position of the request wire
         * @return the read position
         */
        std::size_t read_point() override;
        /**
         * @brief dispose of the request message that has been read by payload()
         */
        void dispose() override;
        /**
         * @brief wake up the worker thread waiting for a request in peep(), which makes peep() throw once
         */
        void notify() override;

        // for mainly client, except for terminate request from server
        /**
         * @brief write a request message into the request wire
         * @details blocks while the wire has no room, and does nothing after the wire is closed.
         * @param from the payload of the request message
         * @param len the length of the payload
         * @param index the slot index of the request message
         */
        void write(const char* from, std::size_t len, tateyama::common::wire::message_header::index_type index);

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
        /**
         * @brief destruct the object, waiting for the writer thread to finish;
         * the response wire in the shared memory is not released here
         */
        ~response_wire_container_impl() override;
        response_wire_container_impl(response_wire_container_impl const&) = delete;
        response_wire_container_impl(response_wire_container_impl&&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl const&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl&&) = delete;

        /**
         * @brief set the response wire in the shared memory and its buffer address
         * @param wire the response wire in the shared memory
         * @param bip_buffer the address of the buffer of the response wire
         */
        void initialize(tateyama::common::wire::unidirectional_response_wire* wire, char* bip_buffer);
        /**
         * @brief write a response message into the response wire
         * @details writes directly if blockable is true or the wire has room for the response; otherwise the response is queued
         * and written by a writer thread, and subsequent responses are queued while that thread is active.
         * @param from the payload of the response message
         * @param header the header of the response message
         * @param blockable true if the call may block until the wire has room
         */
        void write(const char* from, tateyama::common::wire::response_header header, bool blockable) override;
        /**
         * @brief the body of the writer thread, which writes the queued responses into the response wire until the queue becomes empty
         */
        void operator()();

        /**
         * @brief notify the client of the shutdown of the session
         */
        void notify_shutdown() override;
        /**
         * @brief close the response wire in case of the client timeout of keep alive, waking up the writer waiting for room
         */
        void force_close();

        // for client
        /**
         * @brief wait for a response to arrive and return its header, used by client
         * @return the header of the response, or a header filled with 0 if the wire has been closed or shut down
         * @throws std::runtime_error if no response arrives within the watch interval
         */
        tateyama::common::wire::response_header await();
        /**
         * @brief return the length of the response received by await(), used by client
         * @return the length of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::length_type get_length() const;
        /**
         * @brief return the slot index of the response received by await(), used by client
         * @return the slot index of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::index_type get_idx() const;
        /**
         * @brief return the message type of the response received by await(), used by client
         * @return the message type of the response
         */
        [[nodiscard]] tateyama::common::wire::response_header::msg_type get_type() const;
        /**
         * @brief read the payload of the response received by await() and pop it from the wire, used by client
         * @param to the destination of the payload
         */
        void read(char* to);
        /**
         * @brief close the response wire, used by client
         */
        void close();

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
    server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers);  // for tests

    /**
     * @brief Copy and move constructers are deleted.
     */
    server_wire_container_impl(server_wire_container_impl const&) = delete;
    server_wire_container_impl(server_wire_container_impl&&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl const&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl&&) = delete;

    /**
     * @brief destruct the object, removing the shared memory of the session and calling the clean-up function
     */
    ~server_wire_container_impl() override;

    /**
     * @brief return the request wire
     * @return the pointer to the request wire
     */
    wire_container* get_request_wire() override;
    /**
     * @brief return the response wire
     * @return the reference to the response wire
     */
    response_wire_container& get_response_wire() override;

    /**
     * @brief create resultset wires in the shared memory of the session
     * @param name the name of the resultset wires
     * @param count the number of the resultset wires
     * @return the unique pointer of the resultset wires container
     * @throws std::runtime_error if the resultset wires cannot be created in the shared memory
     */
    unq_p_resultset_wires_conteiner create_resultset_wires(std::string_view name, std::size_t count) override;
    /**
     * @brief return the garbage collector of resultset wires
     * @return the pointer to the garbage collector
     */
    garbage_collector* get_garbage_collector() override;

    /**
     * @brief calculate the size of the shared memory for a session
     * @param datachannel_buffer_size the size of the buffer of each resultset wire
     * @param max_datachannel_buffers the maximum number of resultset wire buffers
     * @return the size of the shared memory in bytes
     */
    static std::size_t proportional_memory_size(std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers);

    /**
     * @brief notify worker thread of the client timeout of keep alive
     */
    void force_close() override;

    // for client
    /**
     * @brief create a resultset wires container for client, attaching to the resultset wires of the name
     * @param name the name of the resultset wires
     * @return the unique pointer of the resultset wires container
     * @throws std::runtime_error if the resultset wires of the name are not found
     */
    std::unique_ptr<resultset_wires_container_impl> create_resultset_wires_for_client(std::string_view name);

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
    ~connection_container();
    /**
     * @brief return the connection queue
     * @return the reference to the connection queue in the shared memory
     */
    tateyama::common::wire::connection_queue& get_connection_queue();

    // for diagnostic
    /**
     * @brief return the number of connection requests in the queue that have been neither accepted nor rejected
     * @return the number of pending connection requests
     */
    [[nodiscard]] std::size_t pending_requests() const;
    /**
     * @brief return the last session id issued by the connection queue, which is counted up for each connection request listened
     * @return the last session id issued
     */
    [[nodiscard]] std::size_t session_id_accepted() const;

    /**
     * @brief calculate the size of the shared memory for the connection, rounded up to the page size
     * @param n the number of sessions
     * @return the size of the shared memory in bytes
     */
    static std::size_t fixed_memory_size(std::size_t n);

private:
    std::string name_;
    std::unique_ptr<boost::interprocess::managed_shared_memory> managed_shared_memory_{};
    tateyama::common::wire::connection_queue* connection_queue_;

    static constexpr std::size_t initial_size = 720;      // obtained by experiment
    static constexpr std::size_t per_size = 112;          // obtained by experiment
};

};  // namespace tateyama::common::wire
