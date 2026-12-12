# Used as CMAKE_PROJECT_INCLUDE for pprinter/ddisasm/compare.
# The installed gtirb package exports "protobuf::libprotobuf" but its config file does not load protobuf.
find_package(Protobuf CONFIG REQUIRED)
