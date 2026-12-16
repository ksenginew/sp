# SP (SQLite Platform)

A collection of hands-on experiments, prototypes, and explorations into database internals, storage engines, indexing, query execution, and data modeling—all built on top of SQLite.

## Repository Structure

* `01-redis-like-kv/` — Experiment #1: Redis-like Embedded Key-Value Store on SQLite

## Experiments

### #1 — Redis-Like Embedded Key-Value Database (SQLite-Based)

An embedded key-value database modeled after Redis semantics and command patterns, implemented on top of SQLite to explore how an ACID-compliant relational engine can power fast, in-process key-value workloads.

#### Goals

* Design a Redis-inspired key-value API (`SET`, `GET`, `DEL`, `EXISTS`, `EXPIRE` / TTL, `INCR`/`DECR`, prefix/range scans, and pipelined/batched operations) backed by SQLite.

* Explore data representation and serialization (e.g., strings, numbers, JSON/structured values, binary blobs, and expiration metadata).

* Benchmark read/write latency and throughput, transaction batching/pipelining, and WAL mode vs. default journal behavior.

* Understand trade-offs between a Redis-like embedded SQLite store and standalone in-memory stores like Redis or dedicated embedded KV engines.

#### Planned / Current Work

* \[ \] Define the core Redis-like KV command surface, TTL/expiration model, and SQLite schema

* \[ \] Implement basic `SET`, `GET`, and `DEL` operations with transactional support

* \[ \] Add TTL/expiration handling, atomic counters (`INCR`/`DECR`), scans, and batch/pipeline execution

* \[ \] Run benchmarks and document findings

#### Notes & Findings


## Future Experiments Ideas

