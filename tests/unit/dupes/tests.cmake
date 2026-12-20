# Unit tests for src/dupes (paths relative to tests/).
dvexo_unit_test(test_dupes
    SOURCES
        unit/dupes/test_dhash.cpp
        unit/dupes/test_similarity.cpp
        unit/dupes/test_exact.cpp
        unit/dupes/test_cache.cpp
        unit/dupes/test_scanner.cpp
        unit/dupes/test_actions.cpp
        unit/dupes/test_finder.cpp
    LIBS dvexo_dupes unofficial::sqlite3::sqlite3)
