# OpenSSL's libcrypto for the Vita (Apache-2.0, licenses/OpenSSL.txt): the WarriorSpy client's login hash, the relay's
# key agreement and sealing. Same release as tools/windows/deps.sh. Only libcrypto is built (no TLS, no sockets), with
# pthread locks (the online menu's worker thread and the game thread both use it) and no automatic openssl.cnf
# (OPENSSLDIR does not exist on the Vita; the failed config load made every algorithm fetch fail). Entropy: OpenSSL's getrandom seed source calls getentropy, which the
# VitaSDK newlib implements with sceKernelGetRandomNumber (the fsw link keeps it, see vita.cmake).
#   FSW_OPENSSL_URL  the release archive; a local copy of the same file may be given (the SHA-256 is checked).
include(ExternalProject)
set(FSW_OPENSSL_URL "https://codeload.github.com/openssl/openssl/tar.gz/refs/tags/openssl-3.5.5"
    CACHE STRING "OpenSSL 3.5.5 source archive for the Vita build")
set(FSW_OPENSSL_SHA256 4ca7d770686ae621c88c78ee20a49c11aaa984c354ed038137ba87850e5386b8)
set(ssl_dir "${CMAKE_BINARY_DIR}/openssl")
ExternalProject_Add(fsw_vita_openssl
  URL "${FSW_OPENSSL_URL}"
  URL_HASH SHA256=${FSW_OPENSSL_SHA256}
  DOWNLOAD_NAME openssl-3.5.5.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP ON
  PREFIX "${ssl_dir}"
  BUILD_IN_SOURCE ON
  CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env CC=${CMAKE_C_COMPILER} AR=${CMAKE_AR} RANLIB=${CMAKE_RANLIB}
    perl Configure linux-generic32 no-shared no-pic no-tests no-apps no-docs no-module no-asm no-sock no-dso no-async
    no-autoload-config no-ui-console no-secure-memory no-afalgeng no-engine no-deprecated no-ssl no-tls no-dtls no-quic
    no-ocsp no-srp no-cms no-ts no-ct no-cmp --with-rand-seed=getrandom
    -DNO_SYSLOG -march=armv7-a -mfpu=neon -mfloat-abi=hard -O2
  BUILD_COMMAND make -j4 build_generated COMMAND make -j4 libcrypto.a
  INSTALL_COMMAND ""
  BUILD_BYPRODUCTS "${ssl_dir}/src/fsw_vita_openssl/libcrypto.a"
  LOG_CONFIGURE ON LOG_BUILD ON LOG_OUTPUT_ON_FAILURE ON)
file(MAKE_DIRECTORY "${ssl_dir}/src/fsw_vita_openssl/include")
add_library(fsw_vita_crypto INTERFACE)
target_link_libraries(fsw_vita_crypto INTERFACE "${ssl_dir}/src/fsw_vita_openssl/libcrypto.a")
target_include_directories(fsw_vita_crypto SYSTEM INTERFACE "${ssl_dir}/src/fsw_vita_openssl/include")
add_dependencies(fsw_vita_crypto fsw_vita_openssl)
add_library(OpenSSL::Crypto ALIAS fsw_vita_crypto)
