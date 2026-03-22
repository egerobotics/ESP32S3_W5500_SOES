# SOES Component
# Clone SOES source into soes_src/:
#   cd components/soes
#   git clone https://github.com/OpenEtherCATsociety/SOES.git soes_src

set(SOES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/soes_src/soes)

set(SOES_SRCS
    ${SOES_DIR}/esc.c
    ${SOES_DIR}/esc_coe.c
    ${SOES_DIR}/esc_eep.c
    ${SOES_DIR}/ecat_slv.c
    # HAL + App
    ${CMAKE_CURRENT_SOURCE_DIR}/esc_hw.c
    ${CMAKE_CURRENT_SOURCE_DIR}/esc_eep.c
    ${CMAKE_CURRENT_SOURCE_DIR}/objectlist.c
)

set(SOES_INCS
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${SOES_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
)

idf_component_register(
    SRCS ${SOES_SRCS}
    INCLUDE_DIRS ${SOES_INCS}
    PRIV_REQUIRES driver esp_eth freertos main
)

# Force include our cc.h before anything else - bypasses angle bracket search issues
target_compile_options(${COMPONENT_LIB} PUBLIC
    -include "${CMAKE_CURRENT_SOURCE_DIR}/include/cc.h"
)

# Enable SOES debug prints
target_compile_definitions(${COMPONENT_LIB} PRIVATE ESC_DEBUG)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format)

