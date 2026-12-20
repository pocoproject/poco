# Poco::MongoDB

C++ client library for MongoDB. It sends commands as BSON documents over
`Poco::Net` sockets and has helpers for authentication, cursors, indexes and
replica sets. It needs MongoDB 3.6 or later, and 5.1 or later for replica sets.

## Documentation

- [MongoDB Overview](doc/00100-MongoDBOverview.page): connections, documents,
  commands, errors, cursors and indexes
- [MongoDB with BSON Literals](doc/00150-MongoDBLiterals.page): inserts, queries,
  updates and aggregations as JSON text, results read into variables
- [MongoDB Replica Sets](doc/00200-MongoDBReplicaSet.page): configuration, read
  preferences, requests after a failure, monitoring
- [MongoDB Server Features](doc/00300-MongoDBServerFeatures.page): which features of
  the server the library supports
- [BSON Overview](../BSON/doc/00100-BSONOverview.page): the document format and its types
- [BSON Literals](../BSON/doc/00200-BSONBuilder.page): the syntax of the literals, value types,
  reading into variables
- [Samples](samples/README.md)

## Quick start

```cpp
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/OpMsgMessage.h"

using namespace Poco::MongoDB;

Connection connection("localhost", 27017);
Database database("test");

Document::Ptr user = new Document;
user->add("name", "Alice").add("age", 30);

auto request = database.createOpMsgMessage("users");
request->setCommandName(OpMsgMessage::CMD_INSERT);
request->documents().push_back(user);

OpMsgMessage response;
connection.sendRequest(*request, response);
```

## Tests

`MongoDB-testrunner` needs a server on `127.0.0.1:27017` for the tests that send
requests.
