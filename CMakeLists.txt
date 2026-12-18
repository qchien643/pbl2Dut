cmake_minimum_required(VERSION 3.16)
project(pbl2 LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()
add_library(murmurhash3 STATIC third_party/murmurhash3/MurmurHash3.cpp)
target_include_directories(murmurhash3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/murmurhash3)
add_library(cinema_services
    src/shared/data_structures/BitArray.cpp
    src/shared/hashing/HashFunction.cpp
    src/shared/hashing/DoubleHashing.cpp
    src/shared/data_structures/BloomFilter.cpp
    src/entities/Film.cpp
    src/entities/Auditorium.cpp
    src/entities/Seat.cpp
    src/entities/Screening.cpp
    src/entities/Ticket.cpp
    src/shared/helpers/FieldValidation.cpp
    src/shared/helpers/TextNormalization.cpp
    src/shared/helpers/TextSearch.cpp
    src/repositories/FilmRepository.cpp
    src/repositories/ScreeningRepository.cpp
    src/repositories/SeatRepository.cpp
    src/repositories/TicketRepository.cpp
    src/repositories/RoomStorage.cpp
    src/persistence/TextFile.cpp
    src/persistence/EntityFile.cpp
    src/services/CatalogService.cpp
    src/services/ScreeningService.cpp
    src/services/TicketService.cpp
    src/services/SeatMap.cpp
    src/shared/helpers/DateTimeHelper.cpp
    src/persistence/CinemaDatabase.cpp
)
target_include_directories(cinema_services PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(cinema_services PUBLIC cxx_std_17)

foreach(structure IN ITEMS LinkedList HashTable Matrix2D BloomFilter Entity Repository TicketIndex Service DependencyInjection CinemaDatabase FilmSearch Search ErrorContract)
    add_executable(${structure}Test tests/${structure}Test.cpp)
    target_include_directories(${structure}Test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_features(${structure}Test PRIVATE cxx_std_17)
    add_test(NAME ${structure} COMMAND ${structure}Test)
endforeach()
target_link_libraries(HashTableTest PRIVATE cinema_services)
target_link_libraries(BloomFilterTest PRIVATE cinema_services)
target_link_libraries(EntityTest PRIVATE cinema_services)
target_link_libraries(RepositoryTest PRIVATE cinema_services)
target_link_libraries(TicketIndexTest PRIVATE cinema_services)
target_link_libraries(ServiceTest PRIVATE cinema_services)
target_link_libraries(DependencyInjectionTest PRIVATE cinema_services)
target_link_libraries(CinemaDatabaseTest PRIVATE cinema_services)
target_link_libraries(FilmSearchTest PRIVATE cinema_services)
target_link_libraries(SearchTest PRIVATE cinema_services)
target_link_libraries(ErrorContractTest PRIVATE cinema_services)
add_executable(FilmSearchBenchmark tools/FilmSearchBenchmark.cpp)
target_link_libraries(FilmSearchBenchmark PRIVATE cinema_services)
add_executable(BloomFilterBenchmark tools/BloomFilterBenchmark.cpp)
target_link_libraries(BloomFilterBenchmark PRIVATE cinema_services murmurhash3)
add_executable(ScreeningFilterBenchmark tools/ScreeningFilterBenchmark.cpp)
target_link_libraries(ScreeningFilterBenchmark PRIVATE cinema_services)
add_executable(TicketIndexBenchmark tools/TicketIndexBenchmark.cpp)
target_link_libraries(TicketIndexBenchmark PRIVATE cinema_services)
add_test(NAME TicketIndexComparison COMMAND TicketIndexBenchmark ${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed 1)
set_tests_properties(TicketIndexComparison PROPERTIES TIMEOUT 60)
add_executable(HashIndexBenchmark tools/HashIndexBenchmark.cpp)
target_link_libraries(HashIndexBenchmark PRIVATE cinema_services murmurhash3)
add_test(NAME HashIndex COMMAND HashIndexBenchmark ${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed 1)
add_test(NAME HashSearch COMMAND HashIndexBenchmark ${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed 1 --search)
set_tests_properties(HashIndex HashSearch PROPERTIES TIMEOUT 60)
add_test(NAME ScreeningFilter COMMAND ScreeningFilterBenchmark ${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed 1)
add_test(NAME SampleData COMMAND FilmSearchBenchmark ${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed 1)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME InterruptedSave COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_interrupted_save.py $<TARGET_FILE:CinemaDatabaseTest>)
    set_tests_properties(InterruptedSave PROPERTIES TIMEOUT 60)
    add_test(NAME SampleGenerator COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_sample_data.py)
    add_test(NAME BloomHashComparison COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/bloom_filter_experiment.py
        --benchmark $<TARGET_FILE:BloomFilterBenchmark> --target-fpr .01 --capacity 1000
        --compare-hashes --batches 1 --check)
    set_tests_properties(BloomHashComparison PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} TIMEOUT 60)
endif()

option(BUILD_GUI "Build the Qt Widgets application and UI checks" ON)
if(BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    add_library(cinema_gui src/gui/CinemaWindow.cpp src/gui/ErrorMessages.cpp)
    target_link_libraries(cinema_gui PUBLIC cinema_services Qt6::Widgets)
    add_executable(cinema src/main.cpp)
    target_link_libraries(cinema PRIVATE cinema_gui)
    target_compile_definitions(cinema PRIVATE PBL2_DEFAULT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/sample-reviewed")
    add_executable(CinemaWindowTest tests/CinemaWindowTest.cpp)
    target_link_libraries(CinemaWindowTest PRIVATE cinema_gui)
    add_test(NAME CinemaWindow COMMAND CinemaWindowTest)
    set_tests_properties(CinemaWindow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()
