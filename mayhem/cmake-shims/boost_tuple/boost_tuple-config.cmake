# Shim: header-only Boost.tuple component (Debian libboost-dev ships the headers, not this config).
if(NOT TARGET Boost::tuple)
  add_library(Boost::tuple INTERFACE IMPORTED)
  target_link_libraries(Boost::tuple INTERFACE Boost::headers)
endif()
set(boost_tuple_FOUND TRUE)
