add_library(mdr_locale STATIC
    archiviolocale.h archiviolocale.cpp
    payloadvendita.h payloadvendita.cpp
    operazionicassa.h operazionicassa.cpp
    clientserver.h clientserver.cpp
    ricercaserver.h ricercaserver.cpp
    sincronizzatore.h sincronizzatore.cpp
    firma.h firma.cpp chiaveaggiornamenti.h
    aggiornatore.h aggiornatore.cpp
)

target_include_directories(mdr_locale PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(mdr_locale PUBLIC mdr_core mdr_fiscal Qt6::Sql Qt6::Network)
if(WIN32)
    target_link_libraries(mdr_locale PRIVATE bcrypt)   # verifica firme degli aggiornamenti
else()
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)   # lo stesso, su Linux
    target_link_libraries(mdr_locale PRIVATE OpenSSL::Crypto)
endif()
