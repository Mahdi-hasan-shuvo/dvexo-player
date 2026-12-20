# dvexo_dupes: duplicate finder logic (no UI, no libmpv). Runs inside worker.exe.
dvexo_library(dvexo_dupes
    actions.cpp
    best_copy.cpp
    bk_tree.cpp
    dhash.cpp
    duplicate_finder.cpp
    hashing.cpp
    media_cache.cpp
    media_kind.cpp
    multi_index.cpp
    scan_control.cpp
    scanner.cpp
    similarity.cpp)
target_link_libraries(dvexo_dupes
    PUBLIC dvexo_common
    PRIVATE unofficial::sqlite3::sqlite3 xxHash::xxhash WIL::WIL shell32 ole32)
