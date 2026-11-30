# Shim: map vcpkg's libuv CONFIG package onto Debian's libuv1-dev.
if(NOT TARGET libuv::uv)
  find_library(_EQ_UV_LIB NAMES uv REQUIRED)
  add_library(libuv::uv UNKNOWN IMPORTED)
  set_target_properties(libuv::uv PROPERTIES IMPORTED_LOCATION "${_EQ_UV_LIB}")
endif()
