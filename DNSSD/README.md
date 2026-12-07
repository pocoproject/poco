POCO DNS-SD (Zeroconf) Wrapper Library for Bonjour and Avahi
============================================================

This is a POCO-based wrapper library providing an easy-to-use and
unified programming interface to Apple Bonjour and Avahi libraries
implementing DNS Service Discovery (DNS-SD, also known as Zeroconf).

Prerequisites
-------------

The [Apple Bonjour SDK](https://developer.apple.com/bonjour/) is needed on Windows (and OS X, of course). The Avahi client libraries are needed on Linux.

Getting Started
---------------

DNSSD is built with CMake when `ENABLE_DNSSD` is ON. `ENABLE_DNSSD_AVAHI` or
`ENABLE_DNSSD_BONJOUR` selects the implementation; `ENABLE_DNSSD_DEFAULT`
selects Bonjour on Apple platforms and Avahi elsewhere.

    $ cmake -S . -B cmake-build -DENABLE_DNSSD=ON -DENABLE_DNSSD_DEFAULT=ON
    $ cmake --build cmake-build --parallel

See the [doc](https://github.com/pocoproject/poco-dnssd/tree/master/doc) directory for documentation and the samples directory for sample 
applications.


License
-------

Boost Software License 1.0
