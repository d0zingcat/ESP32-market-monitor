idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES port_bsp app_bsp user_app lan_wake nvs_flash
)

# Regenerate secrets.h from repo-root .env before each build (no-op if .env missing).
set(RLCD_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_custom_command(
    TARGET ${COMPONENT_LIB}
    PRE_BUILD
    COMMAND python3 "${RLCD_REPO_ROOT}/tools/gen_secrets.py"
    WORKING_DIRECTORY "${RLCD_REPO_ROOT}"
    COMMENT "Generating firmware/main/secrets.h from .env"
)
