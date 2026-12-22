# Configuration file parameters

The tsurugi configuration parameters can be set in the following ini file format. 

```
[section]
parameter=value
```

Below is a list of parameters supported for each section.

## cc section

Section name
  - cc

Target component
  - Transactional KVS (shirakami)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| epoch_duration  | Integer | Length of the epoch (us). The default is 3000. |
| waiting_resolver_threads | Integer | Number of threads that process the waiting and pre-commit of the LTXs in the waiting list. Default is 2. |
| index_restore_threads | Integer | Number of threads that process index recovery from datastore on startup. The default value is the number of physical cores. If set to 0, index recovery is processed sequentially by a single thread. | Setting a value larger than the number of physical cores, such as the number of logical cores, makes the recovery slower. Each thread uses 32 MiB of read buffers. |
| dev_iterator_based_scan | Boolean (true/false) | Make scan operations iterator-based. | This is for development and may be deleted in the future. |

## datastore section

Section name
  - datastore

Target component
  - Data store
  - Transactional KVS (shirakami)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| log_location | String | Path to the directory where the log is stored | This is a required parameter, and if it is not set, DB fails to start. |
| recover_max_parallelism | Integer | Number of threads that sort log entries during datastore recovery on startup and during online compaction. The default is 8. | Each thread uses up to 256 MiB of memory for its sort buffer, so the default setting uses about 2 GiB of memory, both on startup and while online compaction is running. Lower the value on a machine with little memory. A value less than 1 causes DB startup to fail. |

## sql section

Section name
  - sql

Target component
  - SQL Service Resource (jogasaki)


| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| thread_pool_size | Integer | Number of threads used by the task scheduler in the SQL service. The default value is set according to the environment by the following formula. MIN( <default worker coefficient> * <number of physical cores>, <maximum default worker count> ) If the result is less than 1, it is set to 1. Here, the default worker coefficient = 0.8, and the maximum default worker count = 32. |
| enable_index_join | Boolean (true/false) | Whether to use index-based join processing for performance improvement. The default value is true. | This is for development and may be deleted in the future. |
| stealing_enabled | Boolean (true/false) | Whether the scheduler steals tasks to utilize idle CPU cores. The default value is true. |
| default_partitions | Integer | Number of partitions when data is divided for parallelizable relational operators. The default value is 5. | |
| use_preferred_worker_for_current_thread | Boolean (true/false) | Whether the scheduler uses a fixed worker for each thread that submits a task. The default is true. | This is for development and may be deleted in the future. |
| stealing_wait | Integer | Coefficient of the number of times the task queue is checked before the worker of the task scheduler performs stealing. The worker checks its task queue more times by <number of workers> * <stealing_wait>. The default value is 1. | This is for development and may be deleted/changed in the future. |
| task_polling_wait | Integer | Time (us) the worker of the task scheduler waits until the next polling when it fails to check its task queue or steal candidates. The default value is 0. | This is for development and may be deleted/changed in the future. |
| enable_hybrid_scheduler | Boolean (true/false) | Whether to use the hybrid scheduler. The default value is true. | This is for development and may be deleted in the future. |
| lightweight_job_level | Integer | Threshold to define jobs that end quickly. Jobs with a level equal to or below this value are classified as jobs that end quickly and are candidates to be executed by the request thread. If 0 is specified, all jobs are treated as not ending quickly. The default value is 0. This is effective only when enable_hybrid_scheduler=true. The job level is determined by the executed statement. For details, see [`jogasaki::plan::statement_work_level_kind`](https://github.com/project-tsurugi/jogasaki/blob/497de010a018149cb22edc4ce780ab12734bc409/src/jogasaki/plan/statement_work_level.h#L24) | This is for development and may be deleted/changed in the future. |
| busy_worker | Boolean (true/false) | Whether the worker of the task scheduler checks the task queue frequently. The default is false. | This is for development and may be deleted in the future. |
| watcher_interval | Integer | Interval (us) the conditional worker in the task scheduler waits until the next resumption. The default value is 1000. | This is for development and may be deleted/changed in the future. |
| worker_try_count | Integer | Number of times the worker of the task scheduler checks its task queue before suspension. This is effective only when busy_worker=false. The default value is 1000. | This is for development and may be deleted/changed in the future. |
| worker_suspend_timeout | Integer | Time (us) the worker of the task scheduler waits until it resumes after suspension. This is effective only when busy_worker=false. The default value is 1000000. | This is for development and may be deleted/changed in the future. |
| commit_response | String | Default value for commit waiting. Select one of the following: (ACCEPTED, AVAILABLE, STORED, PROPAGATED). The default is STORED. | By explicitly specifying it at commit from the client, the above setting can be overwritten for each transaction. |
| dev_profile_commits | Boolean (true/false) | Whether to output profiling information for commit processing. The default value is false. | This is for development and may be deleted in the future. |
| dev_return_os_pages | Boolean (true/false) | Whether to return pages to the OS when they are returned to the memory management page pool. The default value is false. | This is for development and may be deleted in the future. |
| dev_omit_task_when_idle | Boolean (true/false) | Whether to skip scheduling tasks for durability callback processing when there are no durable waiting transactions. The default value is true. | This is for development and may be deleted in the future. |
| plan_recording | Boolean (true/false) | Whether to output the `stmt_explain` item (SQL execution plan) in the Altimeter event log. The default value is false. |
| dev_try_insert_on_upserting_secondary | Boolean (true/false) | Whether to execute INSERT before INSERT OR REPLACE for tables with secondary indexes. The default value is true. | This is for development and may be deleted in the future. |
| dev_scan_concurrent_operation_as_not_found | Boolean (true/false) | Whether to treat records detected as concurrently inserted during scan operations (WARN_CONCURRENT_INSERT) as non-existent. The default value is true. | This is for development and may be deleted in the future. |
| dev_point_read_concurrent_operation_as_not_found | Boolean (true/false) | Whether to treat records detected as concurrently inserted during point read operations (WARN_CONCURRENT_INSERT) as non-existent. The default value is true. | This is for development and may be deleted in the future. |
|lowercase_regular_identifiers| Boolean (true/false) | Whether to lowercase the identifiers such as table names. This configuration is available only on new SQL compiler. The default value is false.||
|scan_block_size| Integer | Max records processed by scan operator before yielding to other tasks. The default is 100. | This is for development and may be deleted in the future. |
|scan_yield_interval| Integer | Max time (ms) processed by scan operator before yielding to other tasks. The default is 1. | This is for development and may be deleted in the future. |
|dev_thousandths_ratio_check_local_first| Integer | This parameter defines whether the worker of the task scheduler gives priority to dequeue the local task queue or the sticky task queue. Specify the number of times (greater than or equal to 1 and less than 1000) to give priority to the local task queue out of 1000 dequeue executions. The default is 100. |This is for development and may be deleted in the future. |
|dev_direct_commit_callback| Boolean (true/false) | Whether commit processing thread in shirakami directly notifies client of commit result. Effective only when `commit_response` is either `ACCEPTED` or `AVAILABLE`. The default value is false. | This is for development and may be deleted in the future. |
|scan_default_parallel| Integer | Maximum Degree of Parallelism for Scan Tasks. The default is 4. | This is for development and may be deleted in the future. |
|dev_inplace_teardown| Boolean (true/false) | Whether to process job completion (teardown) on current thread without creating new task. The default value is true. | This is for development and may be deleted in the future. |
|dev_inplace_dag_schedule| Boolean (true/false) | Whether to process state management by plan scheduler (dag controller) on current thread without creating new task. The default value is true. | This is for development and may be deleted in the future. |
|enable_join_scan| Boolean (true/false) | Whether to enable `join_scan`, an operator that scans and searches for candidates using a portion (prefix) of the data in an index-join process, when the data for the whole key columns are not available. Effective only if `enable_index_join=true`. The default value is true. | This is for development and may be deleted in the future. |
|dev_rtx_key_distribution| String | Specifies the method used to split key range used by RTX parallel scan. Choose one of the following `simple`, `uniform`, or `sampling`. Valid only if `scan_default_parallel > 0`. Default is `uniform` | This is for development and may be deleted in the future. |
|dev_enable_blob_cast| Boolean (true/false) | Whether to enable cast expression with BLOB/CLOB. The default value is true.| This is for development and may be deleted in the future.|
|max_result_set_writers| Integer | The maximum number of writers for a result set. The default value is 64. | The value must be greater than 0 and less than or equal to 256. |
| dev_core_affinity | Boolean (true/false) | Determines whether the task scheduler’s worker threads are pinned to (logical) CPU cores. Default is `false`. When `true`, cores are assigned sequentially starting from `dev_initial_core`. Effective only if `dev_force_numa_node` is not specified and `dev_assign_numa_nodes_uniformly = false`. | This is for development and may be deleted in the future. |
| dev_initial_core | Integer | First CPU core number (0-based) when assigning cores. Effective only when `dev_core_affinity = true`. Default is `1`. | This is for development and may be deleted in the future. |
| dev_assign_numa_nodes_uniformly | Boolean (true/false) | Uniformly distributes the task scheduler’s worker threads across NUMA nodes. Default is `false`. Effective only when `dev_core_affinity = false` and `dev_force_numa_node` is not specified. | This is for development and may be deleted in the future. |
| dev_force_numa_node | Integer | Forces all task scheduler worker threads onto a specific NUMA node. Specify the node number (0-based). Effective only when `dev_core_affinity = false` and `dev_assign_numa_nodes_uniformly = false`. Default is *not specified* (no node affinity). | This is for development and may be deleted in the future. |
|dev_enable_disjunction_range_hinting| Boolean (true/false) | Determine whether the column value ranges are extracted from conditions containing `OR`. The default value is `true`. | This is for development and may be deleted in the future. |
|dev_apply_max_polls | Integer | maximum number of polling before apply operator yields when it receives UDTF result records and the next record is not ready yet. The default value is 0. | This is for development and may be deleted in the future. |
|dev_enable_maintenance_thread| Boolean (true/false) | Whether SQL engine starts maintenance thread to process storages background. The default value is `true`. | This is for development and may be deleted in the future. |
|dev_maintenance_interval_ms | Integer | The interval (ms) between resume and suspension of maintenance thread. The default value is 100. |This is for development and may be deleted in the future. |
|dev_enable_truncate| Boolean (true/false) | Whether to support TRUNCATE TABLE statement. Default is `true`. | This is for development and may be deleted in the future. |
|dev_enable_scan_limit| Boolean (true/false) | Whether the scan operator honors the row count given by the SQL compiler for TOP-N optimization (passes runtime_feature::scan_limit to the compiler). The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_ordered_scan| Boolean (true/false) | Whether the scan operator outputs records in the order of the direction given by the SQL compiler for TOP-N optimization (passes runtime_feature::ordered_scan). The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_ordered_forward| Boolean (true/false) | Whether the forward exchange keeps the order of its input and output for TOP-N optimization (passes runtime_feature::ordered_forward). Effective only when `dev_enable_ordered_scan = true`. The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_backward_scan| Boolean (true/false) | Whether the scan operator reads the index in reverse order when the SQL compiler gives the backward direction, for TOP-N optimization (passes runtime_feature::backward_scan). Effective only when `dev_enable_scan_limit = true` or `dev_enable_ordered_scan = true`. The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_ties_ordered_by_primary_key| Boolean (true/false) | Whether to tell the SQL compiler that the secondary index entries with the same key are ordered by the primary key, for TOP-N optimization (gives index_feature::ties_ordered_by_primary_key). The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_apply_preserves_order| Boolean (true/false) | Whether to tell the SQL compiler that the apply operator outputs records in the order of its input records, for TOP-N optimization (passes runtime_feature::apply_preserves_order). The default value is `true`. | This is for development and may be deleted in the future. |
|dev_enable_early_stop| Boolean (true/false) | Whether the forward exchange with row count stops its upstream early when it receives the records of the count. The default value is `true`. | This is for development and may be deleted in the future. |
|dev_scan_impl| String | Scan implementation of the transaction engine used by the scan operator. One of `auto` (SQL engine chooses for each statement), `legacy` (always the legacy scan) or `iscan` (always the iterator-based scan). The default value is `auto`. | This is for development and may be deleted in the future. |
|dev_index_equivalent_selectivity| Number | The selectivity factor for each equivalent condition on the index key, used by the SQL compiler to estimate the index candidates. It must be greater than 0 and less than or equal to 1. The default value is 0.1. | This is for development and may be deleted in the future. |
|dev_index_full_bound_selectivity| Number | The selectivity factor for the range condition with both bounds on the index key, used by the SQL compiler to estimate the index candidates. It must be greater than 0 and less than or equal to 1. The default value is 0.3. | This is for development and may be deleted in the future. |
|dev_index_half_bound_selectivity| Number | The selectivity factor for the range condition with only one bound on the index key, used by the SQL compiler to estimate the index candidates. It must be greater than 0 and less than or equal to 1. The default value is 0.6. | This is for development and may be deleted in the future. |
|dev_index_selectivity_decay| Number | The decay of the selectivity factors for the conditions on the subsequent keys of the composite index key, used by the SQL compiler to estimate the index candidates. It must be greater than or equal to 0 and less than or equal to 1. With 1, the key columns are regarded as independent. The default value is 1.0. | This is for development and may be deleted in the future. |
|dev_index_indirect_access_weight| Number | The weight applied by the SQL compiler to the secondary index access which looks up the primary index again, when it chooses the index. It must be greater than 0. The default value is 2.0. | This is for development and may be deleted in the future. |
|dev_index_sort_cost| Number | The cost factor of sorting added by the SQL compiler to the index candidate without the order required by the downstream, relative to the cost of reading a row. It must be greater than or equal to 0. Effective only when `dev_enable_ordered_scan = true`. The default value is 0.1. | This is for development and may be deleted in the future. |
|dev_index_max_early_stop_limit_count| Integer | The maximum `n` of `ORDER BY ... LIMIT n` for which the SQL compiler chooses the index satisfying the order without comparing the estimation. It must be greater than or equal to 0. Effective only when `dev_enable_scan_limit = true`. The default value is 10000. | This is for development and may be deleted in the future. |
|dev_table_metadata_lock_shards| Integer | The number of shards of the reader lock used to refer to the table metadata (definitions of tables and indices). It must be greater than or equal to 1. If omitted or empty, the default value of the SQL compiler (currently 16) is used. | This is for development and may be deleted in the future. |
|dev_enable_partitioned_table| Boolean (true/false) | Whether to accept the partitioned table statements (`CREATE TABLE ... PARTITION BY`, `ALTER TABLE ... DROP PARTITION`). The default value is false. | This is for development and may be deleted in the future. |
|dev_compiler_stack_guard_size_kb| Integer | The size in KiB of the stack guard region where the SQL compiler runs. If compiling a complex SQL statement exhausts the region, the statement fails with an error. If 0, the stack guard is not used. Otherwise it must be greater than `dev_compiler_stack_guard_margin_kb` and at most 2097152 (2 GiB). The default value is 8192. | This is for development and may be deleted in the future. |
|dev_compiler_stack_guard_margin_kb| Integer | The size in KiB of the margin kept at the end of the stack guard region. An error is raised if the rest of the region is less than this. It must be at least 64, and less than `dev_compiler_stack_guard_size_kb` unless that is 0. The default value is 256. | This is for development and may be deleted in the future. |
|dev_compiler_tree_depth_limit| Integer | The limit of the depth of the syntax tree that the SQL compiler accepts. If 0, the depth is not limited. The default value is 3000. | This is for development and may be deleted in the future. |

## udf section

Section name
  - udf

Target component
  - UDF Service Resource (jogasaki)


| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| plugin_directory | String | Path to the directory where UDF plugins (.so files) are stored. Default value is $TSURUGI_HOME/var/plugins/. ||
| endpoint | String | gRPC server endpoint for communication between Tsurugi Database and UDF servers. Multiple endpoints can be specified using `\|` as a delimiter. When multiple endpoints are specified, the destination is selected in round-robin order. Default value is "dns:///localhost:50051". | If specified in the UDF plugin configuration file, the plugin setting takes precedence. |
| secure | Boolean (true/false) | Whether to use a secure gRPC communication channel. Multiple values can be specified using `\|` as a delimiter. A single value is applied to all `endpoint` entries; otherwise, the number of values must match the number of `endpoint` entries and values are associated by position. The default value is `false`. | If specified in the UDF plugin configuration file, the plugin setting takes precedence. |
| timeout | Integer | UDF RPC call timeout in seconds. If this parameter is not specified, no timeout is set. If set to 0, timeout is disabled. ||

## ipc_endpoint section

Section name
  - ipc_endpoint

Target component  
  - ipc_endpoint(tateyama)    

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| database_name | String | URL to connect to ipc_endpoint. The default value is "tsurugi". | This string is used as a prefix for the file created in /dev/shm. |
| threads | Integer | Maximum number of simultaneous connections to ipc_endpoint. The default value is 104. |
| datachannel_buffer_size | Integer | Buffer size of resultset in KB. The default value is 64. | The maximum raw size that can be handled by ipc is datachannel_buffer_size-4B. |
| max_datachannel_buffers | Integer | Number of writers that can be used simultaneously in one session. The default value is 256. | This parameter is the upper limit for the session, not the entire system (database instance).
| admin_sessions | Integer | Number of sessions for management commands (tgctl). The default value is 1. | The maximum number of sessions for management commands that can be specified is 255, which is separate from the normal maximum number of sessions specified in threads.
| allow_blob_privileged | Boolean (true/false) | Whether BLOBs are allowed in privileged mode or not. The default value is true(allowed). |

## stream_endpoint section

Section name
  - stream_endpoint 

Target component
  - stream_endpoint(tateyama)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| port | Integer | Port number to connect to stream_endpoint. The default value is 12345. |
| threads | Integer | Maximum number of simultaneous connections to stream_endpoint. The default value is 104. |
| enabled | Boolean (true/false) | Enable or disable stream_endpoint when tsurugidb starts. The default value is false (disabled at start).
| allow_blob_privileged | Boolean (true/false) | Whether BLOBs are allowed in privileged mode or not. The default value is false(not allowed). |

## session section

Section name
  - session 

Target component
  - All tateyama components that use sessions

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enable_timeout | Boolean (true/false) | Enable or disable automatic session timeout. The default value is true. |
| refresh_timeout | Integer | Lifetime extension time (seconds) of the session by communication. The default value is 300. |
| max_refresh_timeout | Integer | Maximum value of the lifetime extension time of the session by explicit request (seconds). The default value is 10800. |
| zone_offset | String | An ISO8601-defined string specifying the default time zone offset for the session (in the format `±[hh]:[mm]`, `Z`, etc.) The default value is a string indicating UTC. | 
| authentication_timeout | Integer | Authentication expiration time (seconds), 0 for no expiration. The default value is 0.  |


## system section

Section name
  - system  

Target component
  - tateyama-bootstrap

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
|pid_directory | String | Specify the temporary directory to create lock files such as .pid files (see [process mutex](https://github.com/project-tsurugi/tateyama/blob/master/docs/process-mutex-ja.md)). The default value is /var/lock. | If you run multiple tsurugidb instances on the same server, you need to set the same value for this parameter in the configuration file of all tsurugidb instances. The lock files are also accessed from IPC connections from tsubakuro and others in order to monitor the server's dead/alive status. |

## authentication section

Section name
  - authentication(tateyama)

Target component
  - authentication

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enabled | Boolean(true/false) | Whether to enable the certification mechanism. The default value is false. |
| url | String | URL of the authentication service. The default value is 'http://localhost:8080/harinoki' |
| request_timeout | Number | Authentication service timeout in seconds, 0 for no timeout. The default value is 0. |
| administrators | String | List of administrative users, separated by ','. `*` means all login users are treated as an administrative user. Default value is `*`. |

## grpc_server section

Section name
  - grpc_server

Target component
  - grpc(tateyama)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enabled | Boolean(true/false) | Whether to enable the gRPC server. The default value is false. |
| listen_address | String | The address and port the server listens on. The default value is '0.0.0.0:52345' |
| endpoint | String | Endpoint URI of the gRPC server. When multiple UDF destinations are configured, multiple values can be specified using `\|` as a delimiter. A single value is applied to all UDF destinations; otherwise, the number of values must match `[udf] endpoint` and values are associated by position. The default value is `dns:///localhost:52345`. | If specified in the UDF plugin configuration file, the plugin setting takes precedence. |
| secure | Boolean(true/false) | Whether to enable secure ports for the gRPC server. The default value is false. |
| fullchain_crt | String | Path to the full chain certificate file. No default value, as this must be set when `secure` is true. | Use only when enabling secure ports for the gRPC server.
| server_key | String |  The path to the server key file. No default value, as this must be set when `secure` is true. | Use only when enabling secure ports for the gRPC server.

## distributed_query_coordinator section

Section name
  - distributed_query_coordinator

Target component
  - SQL service and resource (jogasaki)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enabled | Boolean(true/false) | Whether to enable the distributed query coordinator. The default value is false. | When true, at least one destination in `distributed_query_client` is required. When false, `distributed_query_client` is neither used nor validated. |

## distributed_query_remote section

Section name
  - distributed_query_remote

Target component
  - SQL service and resource (jogasaki)
  - grpc(tateyama)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enabled | Boolean(true/false) | Whether to accept catalog retrieval and process execution RPCs as a distributed query worker. The default value is false. | When true, `grpc_server.enabled=true` is required. |

## distributed_query_client section

Section name
  - distributed_query_client

Target component
  - SQL service and resource (jogasaki)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| name | String | Remote server name. The default value is an empty string (no destination). | The name specified by `SERVER` in `CREATE FOREIGN CATALOG`. Separate multiple names with `\|`. Names must follow the common identifier rules used throughout Tsurugi. Duplicate names, `local`, and names starting with `__` are not allowed. |
| uri | String | Destination URI. The default value is an empty string (no destination). | `dns:///host:port` or `unix:///absolute/path`. Separate multiple values with `\|`, matching the number and order of `name`. |
| secure | String | Whether to use TLS for the connection (`true`/`false`). The default value is false. | When specified, use a `\|`-separated list matching the number and order of `name`. When omitted, the default applies to every destination. For UNIX domain sockets, `false` is required. |
| root_cert | String | Root certificates used to verify TLS connections. The default value is `grpc_default`. | `grpc_default` uses the gRPC default root certificates. Otherwise, specify a path to a PEM file containing X.509 certificates. Relative paths are resolved from `TSURUGI_HOME`. When specified, use a `\|`-separated list matching the number and order of `name`. When omitted, the default applies to every destination. Not used when `secure=false`. |

## blob_relay section

Section name
  - blob_relay

Target component
  - blob_relay(data-relay-grpc/server)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
| enabled | Boolean(true/false) | Whether to enable the BLOB relay service. The default value is true |
| session_store | String | Session storage root directory. The default value is 'var/blob/sessions' (relative path) |
| session_quota_size | Integer | Session storage quota size. If not specified, unlimited. The default value is 'not specified' |
| local_enabled | Boolean(true/false) | Whether to enable data transfer using the file system. The default value is true. |
| local_upload_copy_file | Boolean(true/false)  | Whether to copy the original file when uploading using the file system. The default value is false. |
| stream_chunk_size | Integer | Chunk size (in bytes) when transferring data in chunks during download in gRPC streaming. The default value is 1048576. |
|dev_accept_mock_tag | Boolean(true/false) | Whether to accept mocktag (0xffffffffffffffff) in GET operations. The default value is false |

## glog section

Section name
  - glog  

Target component

  - glog (logger)

| Parameter name | Type | Value | Remarks |
|---:| :---: | :--- |---|
|logtostderr | Boolean (true/false) | Output all messages to standard error output instead of the log file. The default value is false. |
|stderrthreshold | Integer | Threshold of log level to output to standard error output. The default value is 2 (equivalent to ERROR). |
|minloglevel | Integer | Log level to output. The default value is 0 (equivalent to INFO). |
|log_dir | String | Directory where log files are output. The default is unspecified (output to the default directory of glog). |
|max_log_size | Integer | Maximum size of log file (unit MB). The default value is 1800. |
|v | Number | Level of detailed logs to output. The default value is 0 (do not output). |
|logbuflevel | Number | Threshold of log level to buffer. Logs with level below this value are buffered. The default value is 0 (equivalent to INFO). |

The default values of parameters that can be set in the glog section are the same as the default values of glog.

## specifying relative path for directory parameters

If a relative path is set in the parameter that specifies the directory, it is resolved as a relative path from the environment variable TSURUGI_HOME.
If the environment variable TSURUGI_HOME is not set, the relative path cannot be resolved, and the tsurugidb startup fails.
If all directories are specified by absolute paths, the setting of the environment variable TSURUGI_HOME does not affect the startup of tsurugidb.
