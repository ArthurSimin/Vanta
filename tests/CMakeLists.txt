find_package(Qt6 6.2 REQUIRED COMPONENTS Test)

function(vanta_add_test name)
    add_executable(${name} ${name}.cpp TestEnvironment.h)
    target_link_libraries(${name} PRIVATE vanta_core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

vanta_add_test(tst_quickadd)
vanta_add_test(tst_library)
vanta_add_test(tst_launch)
vanta_add_test(tst_singleinstance)
vanta_add_test(tst_shortcut)
