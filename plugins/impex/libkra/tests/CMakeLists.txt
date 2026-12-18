kis_add_tests(
    kis_kra_loader_test.cpp
    LINK_LIBRARIES kritaui kritalibkra kritatestsdk
    )


kis_add_test(
    kis_kra_saver_test.cpp
    LINK_LIBRARIES kritaui kritalibkra kritatransformmaskstubs
    )

# Exercise stage boundaries without requiring the rest of the KRA saver suite.
add_test(NAME KritaEXOffstagePaint
         COMMAND kis_kra_saver_test -o "${CMAKE_BINARY_DIR}/KritaEXOffstagePaint.log,txt"
                 testOffstagePaintRoundTripAndPngBounds)
