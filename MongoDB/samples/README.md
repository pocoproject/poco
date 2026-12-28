# Poco::MongoDB samples

| Program | Shows |
|---|---|
| `SQLToMongo` | SQL statements and the MongoDB commands that correspond to them, on one server |
| `ReplicaSet` | connections to a replica set, read preferences, a pool and the topology |
| `ReplicaSetMonitor` | a command-line tool that writes to and reads from a replica set at an interval |
| `URIExample` | the parts of a replica set URI, and a connection made from it |

The [MongoDB Overview](../doc/00100-MongoDBOverview.page) and
[MongoDB Replica Sets](../doc/00200-MongoDBReplicaSet.page) pages of the user guide describe the
library.

## Build

In the root directory of POCO:

```bash
cmake -B build -DENABLE_MONGODB=ON -DENABLE_SAMPLES=ON
cmake --build build --target SQLToMongo ReplicaSet ReplicaSetMonitor URIExample
```

The programs are in `build/bin`. Each returns the exit code 0 if it succeeds, and 1 after an error.

## Servers for the samples

`SQLToMongo` needs a server on `localhost:27017`:

```bash
docker run -d --rm --name mongo-single -p 127.0.0.1:27017:27017 -p '[::1]:27017:27017' mongo:8.0
```

The other programs need a replica set. The default of `ReplicaSet` and `ReplicaSetMonitor` is the
set `rs0` with the members `localhost:27017`, `localhost:27018` and `localhost:27019`; `URIExample`
takes the URI as its argument. A program connects to the members by the names in the configuration
of the set, so `localhost` must lead to every member both from the program and from the other
members. One container with three servers does this:

```bash
docker run -d --rm --name mongo-rs -p 127.0.0.1:27017-27019:27017-27019 \
  -p '[::1]:27017-27019:27017-27019' --entrypoint bash mongo:8.0 -c '
  for port in 27017 27018 27019; do
    mkdir -p /data/$port
    mongod --replSet rs0 --bind_ip_all --port $port --dbpath /data/$port --logpath /data/$port.log --fork
  done
  sleep infinity'
```

After a few seconds, when the servers are running, create the set:

```bash
docker exec mongo-rs mongosh --quiet --eval '
  rs.initiate({_id: "rs0", members: [
    {_id: 0, host: "localhost:27017"},
    {_id: 1, host: "localhost:27018"},
    {_id: 2, host: "localhost:27019"}]})'
```

The ports are published on the loopback addresses only, because the servers have no access control.
`localhost` can lead to either of the two addresses.

`docker stop mongo-single` and `docker stop mongo-rs` remove the containers and their data. Both use
port 27017, so only one of them can run at a time.

## SQLToMongo

```bash
build/bin/SQLToMongo
```

The program has no options. It drops the collection `players` of the database `poco-samples` at the
start and creates it again.

## ReplicaSet

```bash
build/bin/ReplicaSet <command>
```

| Command | Shows |
|---|---|
| `basic` | connects to the primary, queries the server and inserts a document |
| `readpref` | selects members with the read preferences `Primary`, `Secondary`, `PrimaryPreferred` and `Nearest` |
| `failover` | inserts five documents, one per second, and prints the server that each was sent to |
| `pool` | inserts ten documents through a connection pool |
| `topology` | prints the members and their state |

The documents go into collections of the database `test` whose names start with `poco_`. The
environment variables `MONGODB_REPLICA_SET` and `MONGODB_HOSTS` (`host:port`, separated by
commas) select another replica set.

## ReplicaSetMonitor

```bash
build/bin/ReplicaSetMonitor --uri 'mongodb://localhost:27017,localhost:27018/?replicaSet=rs0' -n 10
```

| Option | Meaning | Default |
|---|---|---|
| `-u`, `--uri URI` | URI of the replica set; used instead of `--set` and `--hosts` | `MONGODB_URI` |
| `-s`, `--set NAME` | name of the replica set | `MONGODB_REPLICA_SET`, or `rs0` |
| `-H`, `--hosts HOSTS` | `host:port`, separated by commas | `MONGODB_HOSTS`, or the three members above |
| `-i`, `--interval SECONDS` | time between two checks, 1 to 86400 | `5` |
| `-d`, `--database NAME` | database | `test` |
| `-c`, `--collection NAME` | collection that the program writes to | `poco_monitor` |
| `-n`, `--iterations N` | number of checks | no limit |
| `-v`, `--verbose` | also prints the server of each operation and the tags of the members | off |
| `-h`, `--help` | prints the options | |

Each check inserts a document on the primary and reads with the read preference `PrimaryPreferred`.
To see how the library follows an election, start the program with `-v`, which prints the server of
each operation, and ask the primary to step down while it runs:

```bash
docker exec mongo-rs mongosh --quiet 'mongodb://localhost:27017,localhost:27018/?replicaSet=rs0' --eval 'rs.stepDown()'
```

## URIExample

```bash
build/bin/URIExample 'mongodb://localhost:27017,localhost:27018/?replicaSet=rs0&readPreference=nearest'
```

The program prints the name of the replica set, the read preference of the URI, the members that
were found, the version of the primary and the topology.
