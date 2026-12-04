# MCPConformanceClient

An [MCP](https://modelcontextprotocol.io) client for the client scenarios of the [MCP conformance test suite](https://github.com/modelcontextprotocol/conformance), built on the HTTP client of the POCO AI MCP libraries (`Poco::AI::MCP::HTTP::HTTPClient`), protocol revision 2026-07-28.

The suite starts a server of its own for each scenario and runs the program against it: the URL of the server is the last argument, the name of the scenario is in the environment variable `MCP_CONFORMANCE_SCENARIO`, and what else a scenario gives a client is in `MCP_CONFORMANCE_CONTEXT`. The program does what the scenario asks of a client: it lists and calls tools, reads resources and prompts, answers the requests for input of a server with an input handler (`Client::setInputHandler()`), and gets its access tokens with an OAuth client (`Poco::AI::MCP::HTTP::OAuthClient`).

In the authorization scenarios the program stands in for the user and the browser: the authorization servers of the suite ask nobody and answer the authorization request with the redirect at once, which the program follows by hand. An application takes its user to the authorization server instead, and listens on its redirect URI for the answer.

## Build

CMake builds the program with `-DENABLE_AI_MCP_CONFORMANCE=ON`; the binary is `bin/MCPConformanceClient` in the build directory (`bin/MCPConformanceClientd` in a debug build). The program is a `Poco::Util::Application`: besides the MCP libraries and what they need (Foundation, JSON, Net) it needs Util, and Util needs no XML for it. `-DPOCO_MINIMAL_BUILD=ON -DENABLE_AI_MCP_CONFORMANCE=ON` builds just these, with Util without its XML configuration. With `-DENABLE_NETSSL=ON` as well the program takes https URLs, and links NetSSL and Crypto. A build with the tests (`-DENABLE_TESTS=ON`) and Util builds the program as well; it has XML, which the tests of Util need.

Make builds it with `make AI/MCP/HTTP-tests`, without https; the binary is `AI/MCP/Client/bin/<OS>/<arch>/MCPConformanceClient`. `make POCO_UTIL_NO_XMLCONFIGURATION=1 AI/MCP/HTTP-tests` builds Util without XML for it.

## Running the suite

The suite needs Node.js. Its 0.1 releases do not know protocol revision 2026-07-28; use 0.2.0-alpha.12 or later (`@alpha`):

```bash
npx @modelcontextprotocol/conformance@alpha client --command /path/to/MCPConformanceClient --requirements 2026-07-28
```

`--requirements 2026-07-28` runs the scenarios that revision requires of a client. It also runs, without scoring them, the scenarios of authorization extensions (client credentials, DPoP and others), which the libraries do not implement.

## Running by hand

Without a scenario the program lists the tools of the server at the URL and calls the first one, and ends with 0 if that went well:

```bash
MCPConformanceClient http://127.0.0.1:9000/mcp
MCPConformanceClient --ca-file cert.pem https://127.0.0.1:9000/mcp
```

A program built with NetSSL takes https URLs. It checks the certificate of the server, and its name, against the certificates the system trusts and those in the PEM file given with `--ca-file`. The servers of the suite speak http.
