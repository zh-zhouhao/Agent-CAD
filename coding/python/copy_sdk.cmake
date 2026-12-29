# 每次构建都同步脚本和类型提示，避免将本机 Python 字节码带入运行目录。
file(COPY "${SDK_SOURCE}" DESTINATION "${SDK_DESTINATION}"
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.pyc" EXCLUDE
)
