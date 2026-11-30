# Shim: header-only Boost.dynamic_bitset component (Debian libboost-dev ships the headers, not this config).
if(NOT TARGET Boost::dynamic_bitset)
  add_library(Boost::dynamic_bitset INTERFACE IMPORTED)
  target_link_libraries(Boost::dynamic_bitset INTERFACE Boost::headers)
endif()
set(boost_dynamic_bitset_FOUND TRUE)
