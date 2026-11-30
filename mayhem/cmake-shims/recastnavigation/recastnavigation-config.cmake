# Shim: map vcpkg's recastnavigation onto Debian's librecast-dev
# (headers in /usr/include/recastnavigation, which zone includes as "recastnavigation/...").
foreach(_c Detour DetourCrowd DetourTileCache Recast DebugUtils)
  if(NOT TARGET RecastNavigation::${_c})
    find_library(_EQ_RN_${_c} NAMES ${_c} REQUIRED)
    add_library(RecastNavigation::${_c} UNKNOWN IMPORTED)
    set_target_properties(RecastNavigation::${_c} PROPERTIES
      IMPORTED_LOCATION "${_EQ_RN_${_c}}" INTERFACE_INCLUDE_DIRECTORIES "/usr/include/recastnavigation")
  endif()
endforeach()
