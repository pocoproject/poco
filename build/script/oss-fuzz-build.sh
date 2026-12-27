#!/bin/bash -eu

mkdir -p cmake-build
cd cmake-build

cmake -DBUILD_SHARED_LIBS=OFF -DENABLE_TESTS=ON -DENABLE_FUZZING=ON \
      -DENABLE_ACTIVERECORD=OFF -DENABLE_PAGECOMPILER=OFF \
      -DENABLE_PAGECOMPILER_FILE2PAGE=OFF \
      -DENABLE_REDIS=OFF -DENABLE_MONGODB=OFF -DENABLE_PROMETHEUS=OFF \
      -DENABLE_ACTIVERECORD_COMPILER=OFF \
      -DENABLE_AI_MCP=ON -DENABLE_AI_MCP_HTTP=ON \
      -DENABLE_CPPPARSER=ON \
      ..

make -j$(nproc)

# Copy binaries with preserving historical names
cp bin/JSON-parse-fuzzer $OUT/json_parser_fuzzer
cp bin/JSON-stringify-fuzzer $OUT/json_stringify_fuzzer
cp bin/JSON-var-fuzzer $OUT/json_var_fuzzer
cp bin/XML-parse-fuzzer $OUT/xml_parser_fuzzer
cp bin/Foundation-datetime-fuzzer $OUT/date_time_fuzzer
cp bin/Foundation-misc-fuzzer $OUT/foundation_misc_fuzzer
cp bin/JWT-decode-fuzzer $OUT/jwt_decode_fuzzer
cp bin/Net-mail-parser-fuzzer $OUT/mail_message_fuzzer
cp bin/Net-http-parser-fuzzer $OUT/http_message_fuzzer
cp bin/AIMCP-server-fuzzer $OUT/mcp_server_fuzzer
cp bin/AIMCP-client-fuzzer $OUT/mcp_client_fuzzer
cp bin/AIMCPHTTP-eventstream-fuzzer $OUT/mcp_event_stream_fuzzer
cp bin/CppParser-attributes-fuzzer $OUT/cppparser_attributes_fuzzer
cp bin/Foundation-var-json-fuzzer $OUT/foundation_var_json_fuzzer
cp bin/Zip-archive-fuzzer $OUT/zip_archive_fuzzer
cp bin/Zip-decompress-fuzzer $OUT/zip_decompress_fuzzer
cp bin/Net-address-fuzzer $OUT/net_address_fuzzer
cp bin/Net-cookie-fuzzer $OUT/net_cookie_fuzzer
cp bin/Encodings-decode-fuzzer $OUT/encodings_decode_fuzzer
cp bin/Encodings-encode-fuzzer $OUT/encodings_encode_fuzzer
cp bin/Crypto-x509-fuzzer $OUT/crypto_x509_fuzzer
cp bin/Crypto-key-fuzzer $OUT/crypto_key_fuzzer
cp bin/BSON-document-fuzzer $OUT/bson_document_fuzzer
cp bin/BSON-decimal128-fuzzer $OUT/bson_decimal128_fuzzer
cp bin/BSON-literal-parser-fuzzer $OUT/bson_literal_parser_fuzzer
cp bin/DataSQLite-sql-fuzzer $OUT/datasqlite_sql_fuzzer
cp bin/Util-properties-fuzzer $OUT/util_properties_fuzzer
cp bin/Util-ini-fuzzer $OUT/util_ini_fuzzer
cp bin/Util-xml-config-fuzzer $OUT/util_xml_config_fuzzer
cp bin/BSON-dynamic-value-fuzzer $OUT/bson_dynamic_value_fuzzer

# Seed corpus
zip -q -r -j $OUT/mail_message_fuzzer_seed_corpus.zip $SRC/poco/Net/fuzzing/seed/Mail
zip -q -r -j $OUT/http_message_fuzzer_seed_corpus.zip $SRC/poco/Net/fuzzing/seed/HTTP
zip -q -r -j $OUT/mcp_server_fuzzer_seed_corpus.zip $SRC/poco/AI/MCP/fuzzing/seed/Server
zip -q -r -j $OUT/mcp_client_fuzzer_seed_corpus.zip $SRC/poco/AI/MCP/fuzzing/seed/Client
zip -q -r -j $OUT/mcp_event_stream_fuzzer_seed_corpus.zip $SRC/poco/AI/MCP/HTTP/fuzzing/seed/EventStream
zip -q -r -j $OUT/cppparser_attributes_fuzzer_seed_corpus.zip $SRC/poco/CppParser/fuzzing/seed/Attributes
zip -q -r -j $OUT/date_time_fuzzer_seed_corpus.zip $SRC/poco/Foundation/fuzzing/seed/DateTime
zip -q -r -j $OUT/jwt_decode_fuzzer_seed_corpus.zip $SRC/poco/JWT/fuzzing/seed/Token
zip -q -r -j $OUT/json_parser_fuzzer_seed_corpus.zip $SRC/poco/JSON/fuzzing/seed/JSON
zip -q -r -j $OUT/json_stringify_fuzzer_seed_corpus.zip $SRC/poco/JSON/fuzzing/seed/Var
zip -q -r -j $OUT/json_var_fuzzer_seed_corpus.zip $SRC/poco/JSON/fuzzing/seed/Var
zip -q -r -j $OUT/foundation_var_json_fuzzer_seed_corpus.zip $SRC/poco/Foundation/fuzzing/seed/VarJSON $SRC/poco/JSON/fuzzing/seed/JSON
zip -q -r -j $OUT/zip_archive_fuzzer_seed_corpus.zip $SRC/poco/Zip/fuzzing/seed/Archive
zip -q -r -j $OUT/zip_decompress_fuzzer_seed_corpus.zip $SRC/poco/Zip/fuzzing/seed/Archive
zip -q -r -j $OUT/net_address_fuzzer_seed_corpus.zip $SRC/poco/Net/fuzzing/seed/Address
zip -q -r -j $OUT/net_cookie_fuzzer_seed_corpus.zip $SRC/poco/Net/fuzzing/seed/Cookie
zip -q -r -j $OUT/encodings_decode_fuzzer_seed_corpus.zip $SRC/poco/Encodings/fuzzing/seed/Decode
zip -q -r -j $OUT/encodings_encode_fuzzer_seed_corpus.zip $SRC/poco/Encodings/fuzzing/seed/Encode
zip -q -r -j $OUT/crypto_x509_fuzzer_seed_corpus.zip $SRC/poco/Crypto/fuzzing/seed/X509
zip -q -r -j $OUT/crypto_key_fuzzer_seed_corpus.zip $SRC/poco/Crypto/fuzzing/seed/Key
zip -q -r -j $OUT/bson_document_fuzzer_seed_corpus.zip $SRC/poco/BSON/fuzzing/seed/Document
zip -q -r -j $OUT/bson_decimal128_fuzzer_seed_corpus.zip $SRC/poco/BSON/fuzzing/seed/Decimal128
zip -q -r -j $OUT/bson_literal_parser_fuzzer_seed_corpus.zip $SRC/poco/BSON/fuzzing/seed/LiteralParser
zip -q -r -j $OUT/datasqlite_sql_fuzzer_seed_corpus.zip $SRC/poco/Data/SQLite/fuzzing/seed/SQL
zip -q -r -j $OUT/util_properties_fuzzer_seed_corpus.zip $SRC/poco/Util/fuzzing/seed/Properties
zip -q -r -j $OUT/util_ini_fuzzer_seed_corpus.zip $SRC/poco/Util/fuzzing/seed/Ini
zip -q -r -j $OUT/util_xml_config_fuzzer_seed_corpus.zip $SRC/poco/Util/fuzzing/seed/XMLConfig
zip -q -r -j $OUT/bson_dynamic_value_fuzzer_seed_corpus.zip $SRC/poco/BSON/fuzzing/seed/Document

# Dictionaries
cp $SRC/poco/XML/fuzzing/xml.dict $OUT/xml_parser_fuzzer.dict
cp $SRC/poco/AI/MCP/fuzzing/mcp.dict $OUT/mcp_server_fuzzer.dict
cp $SRC/poco/AI/MCP/fuzzing/mcp.dict $OUT/mcp_client_fuzzer.dict
cp $SRC/poco/AI/MCP/HTTP/fuzzing/eventstream.dict $OUT/mcp_event_stream_fuzzer.dict
cp $SRC/poco/JWT/fuzzing/jwt.dict $OUT/jwt_decode_fuzzer.dict
cp $SRC/poco/JSON/fuzzing/json.dict $OUT/json_parser_fuzzer.dict
cp $SRC/poco/JSON/fuzzing/json.dict $OUT/json_stringify_fuzzer.dict
cp $SRC/poco/JSON/fuzzing/json.dict $OUT/json_var_fuzzer.dict
cp $SRC/poco/Net/fuzzing/http.dict $OUT/http_message_fuzzer.dict
cp $SRC/poco/Net/fuzzing/mail.dict $OUT/mail_message_fuzzer.dict
cp $SRC/poco/JSON/fuzzing/json.dict $OUT/foundation_var_json_fuzzer.dict
cp $SRC/poco/Zip/fuzzing/zip.dict $OUT/zip_archive_fuzzer.dict
cp $SRC/poco/Zip/fuzzing/zip.dict $OUT/zip_decompress_fuzzer.dict
cp $SRC/poco/Net/fuzzing/address.dict $OUT/net_address_fuzzer.dict
cp $SRC/poco/Net/fuzzing/cookie.dict $OUT/net_cookie_fuzzer.dict
cp $SRC/poco/Crypto/fuzzing/x509.dict $OUT/crypto_x509_fuzzer.dict
cp $SRC/poco/Crypto/fuzzing/pem.dict $OUT/crypto_key_fuzzer.dict
cp $SRC/poco/BSON/fuzzing/bson.dict $OUT/bson_document_fuzzer.dict
cp $SRC/poco/BSON/fuzzing/decimal128.dict $OUT/bson_decimal128_fuzzer.dict
cp $SRC/poco/BSON/fuzzing/literal.dict $OUT/bson_literal_parser_fuzzer.dict
cp $SRC/poco/Data/SQLite/fuzzing/sql.dict $OUT/datasqlite_sql_fuzzer.dict
cp $SRC/poco/Util/fuzzing/properties.dict $OUT/util_properties_fuzzer.dict
cp $SRC/poco/Util/fuzzing/ini.dict $OUT/util_ini_fuzzer.dict
cp $SRC/poco/XML/fuzzing/xml.dict $OUT/util_xml_config_fuzzer.dict
cp $SRC/poco/BSON/fuzzing/bson.dict $OUT/bson_dynamic_value_fuzzer.dict
