# 主库和独立导出工程共用源码清单，各自生成能力配置。
set(M1104_JSON_SOURCES
  "${CMAKE_CURRENT_LIST_DIR}/../../src/extensions/json/access.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../../src/extensions/json/codec.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../../src/extensions/json/detail/cjson.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../../src/extensions/json/detail/nlohmann.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../../src/extensions/json/detail/rapidjson.cpp"
)
