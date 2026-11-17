# Application manifests are compiled into resources, so link executables directly
# without CMake's Visual Studio manifest wrapper or an llvm-mt dependency.
set(CMAKE_CXX_LINK_EXECUTABLE
    "<CMAKE_LINKER> /nologo <OBJECTS> /out:<TARGET> /implib:<TARGET_IMPLIB> /pdb:<TARGET_PDB> <LINK_FLAGS> <LINK_LIBRARIES>")
