# MCPConformanceServer

An [MCP](https://modelcontextprotocol.io) server for the [MCP conformance test suite](https://github.com/modelcontextprotocol/conformance), built on the POCO AI MCP libraries (`Poco::AI::MCP`, `Poco::AI::MCP::HTTP`), protocol revision 2026-07-28. It offers the tools, resources and prompts the suite asks of a server under test, and so shows one of everything the libraries offer a server:

- tools that return every kind of content, and one that fails;
- progress notifications, on an event stream over HTTP;
- resources, a resource template and a resource whose updates a client can subscribe to;
- prompts, with completion for their arguments;
- requests for input from the client (elicitation, sampling, roots), with a signed request state (`RequestStateSigner`);
- `subscriptions/listen`, with tools that change the lists of tools and prompts.

The fixtures are in `src/Fixtures.cpp`.

## Build

CMake builds the program with `-DENABLE_AI_MCP_CONFORMANCE=ON`; the binary is `bin/MCPConformanceServer` in the build directory (`bin/MCPConformanceServerd` in a debug build). The program is a `Poco::Util::ServerApplication`: besides the MCP libraries and what they need (Foundation, JSON, Net) it needs Util, and Util needs no XML for it. `-DPOCO_MINIMAL_BUILD=ON -DENABLE_AI_MCP_CONFORMANCE=ON` builds just these, with Util without its XML configuration. With `-DENABLE_NETSSL=ON` as well the program speaks https, and links NetSSL and Crypto. A build with the tests (`-DENABLE_TESTS=ON`) and Util builds the program as well; it has XML, which the tests of Util need.

Make builds it with `make AI/MCP/HTTP-tests`, without https; the binary is `AI/MCP/Server/bin/<OS>/<arch>/MCPConformanceServer`. `make POCO_UTIL_NO_XMLCONFIGURATION=1 AI/MCP/HTTP-tests` builds Util without XML for it.

## Running

```bash
MCPConformanceServer                 # http://127.0.0.1:3000/mcp
MCPConformanceServer --port 9000     # another port
MCPConformanceServer --host 0.0.0.0  # every interface: the server signs nobody in
MCPConformanceServer --origin http://localhost:5173   # a page that may call it from a browser
MCPConformanceServer --stdio         # standard input and output instead of HTTP
MCPConformanceServer --certificate cert.pem --private-key key.pem   # https://127.0.0.1:3000/mcp
```

The server signs no caller in. Keep it on the loopback interface. On a loopback address it allows requests from its own origin, `http://<address>:<port>` and `http://localhost:<port>` (`https://` with a certificate), which the suite sends; a request from another origin is refused with 403 unless the origin is allowed with `--origin`.

The server runs until it is interrupted (Ctrl-C) or told to end (`SIGTERM`); it then ends the subscriptions of its clients in good order.

## HTTPS

A program built with NetSSL takes the certificate of the server with `--certificate`, a PEM file with the certificate and its chain, and the private key with `--private-key`, a PEM file without a passphrase; without `--private-key` the key is read from the certificate file. The server then speaks https only, TLS 1.2 or later. A certificate for a test:

```bash
openssl req -x509 -newkey rsa:2048 -nodes -keyout key.pem -out cert.pem -days 30 \
    -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
MCPConformanceServer --port 9000 --certificate cert.pem --private-key key.pem &
NODE_EXTRA_CA_CERTS=cert.pem npx @modelcontextprotocol/conformance@alpha server --url https://127.0.0.1:9000/mcp --requirements 2026-07-28 \
    --expected-failures conformance-https-baseline.yml
MCPConformanceClient --ca-file cert.pem https://127.0.0.1:9000/mcp
```

Over https three scenarios of the suite fail, because of how the suite sends their requests; every other scenario passes as over http. `conformance-https-baseline.yml`, next to this file, names the three for the suite, which then fails for another scenario only:

- `dns-rebinding-protection` is written for a server without TLS. It sends a request for the host `evil.example.com`, which the suite's own TLS connection refuses because the certificate is not for that name, and a request with the origin `http://localhost:<port>`, which is not the origin of an https server.
- `http-header-validation` and `http-custom-header-server-validation`, which are not scored yet, send their requests with the plain HTTP client of Node.js whatever the scheme of the URL, and get no answer from a TLS port.

## Running the suite

The suite speaks HTTP and needs Node.js. Its 0.1 releases do not know protocol revision 2026-07-28; use 0.2.0-alpha.12 or later (`@alpha`):

```bash
MCPConformanceServer --port 9000 &
npx @modelcontextprotocol/conformance@alpha server --url http://127.0.0.1:9000/mcp --requirements 2026-07-28
```

`--requirements 2026-07-28` runs the scenarios that revision requires of a server. It also runs, without scoring them, the scenarios of the Tasks extension, which the libraries do not implement.

The workflow `.github/workflows/mcp-conformance.yml` runs the suite against this server, over http and over https, and with the client in `AI/MCP/Client`.
