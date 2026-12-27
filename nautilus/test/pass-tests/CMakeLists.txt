# Plugin pass hooks (plan M3.9). The extension registry freezes with the first engine of the process and the passes of
# the test plugin are registered for the whole process, so these tests are a binary of their own: no other test sees a
# plugin pass, and the statistics of a default compile (`irPasses.pipelineIterations` = 0) stay checkable elsewhere.
if (ENABLE_TRACING)
    nautilus_add_test(nautilus-pass-tests SOURCES PluginPassTest.cpp)
endif ()
