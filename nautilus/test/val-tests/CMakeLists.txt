# The value tests of 0.3 are part of the API-compatibility suite (../api-compat), these are the later ones.
nautilus_add_test(nautilus-value-tests SOURCES
        IntegerOperatorTest.cpp
        ValIntrospectionTest.cpp
        CompilationStatisticsTest.cpp
        ValueConversionTest.cpp
        EXPLICIT
        ValIntrospectionTest.cpp
        CompilationStatisticsTest.cpp
)
