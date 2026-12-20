# 与清单基线 pybind11 3.0.0 的上游 tarball 和校验值保持一致。
# 只安装头文件，避免 vcpkg 的 Python 与用户已有的 CPython 运行时混用。
vcpkg_download_distfile(archive
    URLS "https://codeload.github.com/pybind/pybind11/tar.gz/refs/tags/v${VERSION}"
    FILENAME "pybind11-${VERSION}.tar.gz"
    SHA512 a68a5eb3253db771308ed0922852207e6dc9a3089ad055ba3ccd36690f68b93cad98cc1a3ab822eb653153af2eeef10e6f6272b93314b2da1119e17f6c63337b)
vcpkg_extract_source_archive(source ARCHIVE "${archive}")
file(INSTALL "${source}/include/pybind11" DESTINATION "${CURRENT_PACKAGES_DIR}/include")
vcpkg_install_copyright(FILE_LIST "${source}/LICENSE")
