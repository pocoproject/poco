# Nix shell environment for running Poco::Data::MySQL tests.
#
# Install Nix (if not already installed):
#   sh <(curl -L https://nixos.org/nix/install) --daemon
#
# Usage:
#   nix-shell [--pure]
#
# (--pure is recommended to avoid interference from host environment)
#
# This sets up MariaDB with ODBC driver, creates a test database,
# and provides build_and_test, which builds and runs the MySQL tests
# with CMake in cmake-build-nix-mysql. The database starts automatically and
# stops when the shell exits.
#
# Test database: pocotest (user: pocotest, password: pocotest)

{ pkgs ? import <nixpkgs> {} }:

let
  dataDir = builtins.toString ./.nix-data;
  mysqlDataDir = "${dataDir}/mysql";
in
pkgs.mkShell {
  buildInputs = with pkgs; [
    # Database
    mariadb
    mariadb-connector-c
    unixODBC
    unixODBCDrivers.mariadb
    libtool  # for libltdl

    # Build tools
    cmake
    pkg-config
    gnumake
    gcc
    clang
    openssl
    zlib
    pcre2

    # Standard utilities needed by Poco build
    coreutils
    findutils
    gnugrep
    gnused
    gawk
    hostname
    which
    procps  # ps, pgrep, etc.
    inetutils  # netstat, etc.
  ];

  # ODBC configuration for the tests
  ODBCSYSINI = "${dataDir}/odbc";
  ODBCINI = "${dataDir}/odbc/odbc.ini";

  shellHook = ''
    export DATA_DIR="${dataDir}"
    export MYSQL_DATADIR="${mysqlDataDir}"

    mkdir -p "$DATA_DIR" "$MYSQL_DATADIR" "$ODBCSYSINI"

    # Source tree for build_and_test
    POCO_BASE="$(cd "$DATA_DIR/../../.." && pwd)"
    export POCO_BASE

    # Add MariaDB ODBC driver library path
    export LD_LIBRARY_PATH="${pkgs.unixODBCDrivers.mariadb}/lib/mariadb''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

    cat > "$ODBCSYSINI/odbcinst.ini" << 'EOF'
[MariaDB]
Description = MariaDB ODBC driver
Driver = ${pkgs.unixODBCDrivers.mariadb}/lib/mariadb/libmaodbc.so
FileUsage = 1
EOF

    cat > "$ODBCINI" << 'EOF'
[poco_mysql]
Description = Poco MySQL Test Database
Driver = MariaDB
Server = 127.0.0.1
Port = 3306
Database = pocotest
User = pocotest
Password = pocotest
EOF

    if [ ! -d "$MYSQL_DATADIR/mysql" ]; then
      echo "Initializing MariaDB..."
      mysql_install_db --datadir="$MYSQL_DATADIR" --auth-root-authentication-method=normal
    fi

    start_mysql() {
      if ! pgrep -f "mariadbd.*datadir=$MYSQL_DATADIR" > /dev/null; then
        echo "Starting MariaDB..."
        mariadbd --datadir="$MYSQL_DATADIR" --socket="$DATA_DIR/mysql.sock" --port=3306 --bind-address=127.0.0.1 &
        sleep 3
        mariadb -S "$DATA_DIR/mysql.sock" -u root << 'EOSQL'
CREATE DATABASE IF NOT EXISTS pocotest;
CREATE USER IF NOT EXISTS 'pocotest'@'localhost' IDENTIFIED BY 'pocotest';
CREATE USER IF NOT EXISTS 'pocotest'@'127.0.0.1' IDENTIFIED BY 'pocotest';
GRANT ALL PRIVILEGES ON pocotest.* TO 'pocotest'@'localhost';
GRANT ALL PRIVILEGES ON pocotest.* TO 'pocotest'@'127.0.0.1';
GRANT SUPER ON *.* TO 'pocotest'@'localhost';
GRANT SUPER ON *.* TO 'pocotest'@'127.0.0.1';
FLUSH PRIVILEGES;
EOSQL
        echo "MariaDB started"
      else
        echo "MariaDB already running"
      fi
    }

    stop_mysql() {
      pgrep -f "mariadbd.*datadir=$MYSQL_DATADIR" > /dev/null && \
        mariadb-admin -S "$DATA_DIR/mysql.sock" -u root shutdown 2>/dev/null || echo "MariaDB not running"
    }

    build_and_test() {
      cmake -S "$POCO_BASE" -B "$POCO_BASE/cmake-build-nix-mysql" -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
        -DPOCO_MINIMAL_BUILD=ON -DENABLE_TESTS=ON -DENABLE_DATA_MYSQL=ON \
        -DMYSQL_INCLUDE_DIR=${pkgs.mariadb-connector-c.dev}/include \
        -DMYSQL_LIBRARY=${pkgs.mariadb-connector-c}/lib/mariadb/libmariadb.so || return 1
      cmake --build "$POCO_BASE/cmake-build-nix-mysql" --target DataMySQL-testrunner --parallel "$(nproc)" || return 1
      (cd "$POCO_BASE/cmake-build-nix-mysql/bin" && ./DataMySQL-testrunner -all)
    }

    trap stop_mysql EXIT

    export -f start_mysql stop_mysql build_and_test

    # Auto-start database
    start_mysql

    echo ""
    echo "=== Poco MySQL Test Environment ==="
    echo "MariaDB auto-started (will stop on shell exit)"
    echo "Connect: mariadb -S $DATA_DIR/mysql.sock -u pocotest -ppocotest pocotest"
    echo "Build and run tests: build_and_test"
    echo ""
  '';
}
