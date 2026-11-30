# Shim: map vcpkg's unofficial-libmariadb onto Debian's libmariadb-dev.
if(NOT TARGET unofficial::libmariadb)
  find_library(_EQ_MARIADB_LIB NAMES mariadb REQUIRED)
  add_library(unofficial::libmariadb UNKNOWN IMPORTED)
  set_target_properties(unofficial::libmariadb PROPERTIES
    IMPORTED_LOCATION "${_EQ_MARIADB_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "/usr/include/mariadb")
endif()
set(MARIADB_FOUND TRUE)
