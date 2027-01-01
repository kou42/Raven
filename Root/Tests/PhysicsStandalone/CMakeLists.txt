# 既存テストは変更せず、実体を Raven::PhysicsCPU からリンクする。
function(raven_physics_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE Raven::PhysicsCPU)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES TIMEOUT 120)
endfunction()

raven_physics_test(PhysicsStandaloneMassProperties
    MassPropertiesMain.cpp
    "${raven_include_root}/Raven/Physics/Tests/MassPropertiesSelfTests.cpp"
)
raven_physics_test(PhysicsStandaloneContinuumMaterial ../ContinuumMaterialTests.cpp)
raven_physics_test(PhysicsStandaloneConservationNumerical ../ConservationNumericalTests.cpp)

# 通常の static link で参照しない object の未解決記号も検出する。
add_executable(PhysicsStandaloneWholeArchive Consumer/ExternalConsumerSmoke.cpp)
target_link_libraries(PhysicsStandaloneWholeArchive PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,Raven::PhysicsCPU>"
)
set_target_properties(PhysicsStandaloneWholeArchive PROPERTIES CXX_EXTENSIONS OFF)
add_test(NAME PhysicsStandaloneWholeArchive COMMAND PhysicsStandaloneWholeArchive)
set_tests_properties(PhysicsStandaloneWholeArchive PROPERTIES TIMEOUT 120)

# ヘッダーごとに別の翻訳単位を生成することで、他の include に偶然依存しないことを確認。
set(header_checks)
foreach(header IN LISTS RAVEN_PHYSICS_STANDALONE_HEADERS)
    string(REPLACE "/" "_" name "${header}")
    set(source "${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp")
    file(GENERATE OUTPUT "${source}" CONTENT "#include \"Raven/${header}\"\n")
    list(APPEND header_checks "${source}")
endforeach()
add_library(PhysicsStandaloneHeaderChecks OBJECT ${header_checks})
target_link_libraries(PhysicsStandaloneHeaderChecks PRIVATE Raven::PhysicsCPU)
set_target_properties(PhysicsStandaloneHeaderChecks PROPERTIES CXX_EXTENSIONS OFF)
