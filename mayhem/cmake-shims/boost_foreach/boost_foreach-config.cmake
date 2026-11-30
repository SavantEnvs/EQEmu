# Shim: header-only Boost.foreach component (Debian libboost-dev ships the headers, not this config).
if(NOT TARGET Boost::foreach)
  add_library(Boost::foreach INTERFACE IMPORTED)
  target_link_libraries(Boost::foreach INTERFACE Boost::headers)
endif()
set(boost_foreach_FOUND TRUE)
