# Shim: map vcpkg's unofficial-sodium onto Debian's libsodium-dev.
if(NOT TARGET unofficial-sodium::sodium)
  find_library(_EQ_SODIUM_LIB NAMES sodium REQUIRED)
  add_library(unofficial-sodium::sodium UNKNOWN IMPORTED)
  set_target_properties(unofficial-sodium::sodium PROPERTIES IMPORTED_LOCATION "${_EQ_SODIUM_LIB}")
endif()
