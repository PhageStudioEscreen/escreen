# Shared modules - each module directory declares its own sources via
# pgs_core_*() (see cmake/cmake-ext.cmake).
add_subdirectory(backlist)
add_subdirectory(dbus_dispatch)
add_subdirectory(dbus_handler)
add_subdirectory(libpng)

# cherryrb is a git submodule pointing at the upstream repository, so no
# CMakeLists.txt can be committed inside it - declare its sources from here.
pgs_core_inc(cherryrb)
pgs_core_src_glob("cherryrb/*.c")