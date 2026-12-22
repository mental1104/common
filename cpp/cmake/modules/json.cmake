# 各个后端独立选择；公共节点接口不包含原生 SDK 类型。
option(M1104_ENABLE_JSON_CJSON "Enable the cJSON parser backend" ON)
option(M1104_ENABLE_JSON_RAPIDJSON "Enable the RapidJSON parser backend" ON)
option(M1104_ENABLE_JSON_NLOHMANN "Enable the nlohmann JSON parser backend" ON)
find_path(M1104_RAPIDJSON_INCLUDE_DIR rapidjson/document.h
  PATHS "${PROJECT_SOURCE_DIR}/lib/rapidjson/include")
find_path(M1104_NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp
  HINTS "${PROJECT_SOURCE_DIR}/lib/nlohmann_json/single_include"
    "${PROJECT_SOURCE_DIR}/lib/nlohmann_json/include")

# 能力必须同时满足总开关、具体后端开关和 SDK 条件；配置结果写入生成头。
set(M1104_HAS_JSON_CJSON FALSE)
set(M1104_HAS_JSON_RAPIDJSON FALSE)
set(M1104_HAS_JSON_NLOHMANN FALSE)
# 总开关开启时，未启用后端的 detail 文件只编译报告不可用的分支。
if(M1104_ENABLE_JSON AND M1104_ENABLE_JSON_CJSON AND TARGET CJSON::lib)
  set(M1104_HAS_JSON_CJSON TRUE)
endif()
if(M1104_ENABLE_JSON AND M1104_ENABLE_JSON_RAPIDJSON AND M1104_RAPIDJSON_INCLUDE_DIR)
  set(M1104_HAS_JSON_RAPIDJSON TRUE)
endif()
if(M1104_ENABLE_JSON AND M1104_ENABLE_JSON_NLOHMANN AND M1104_NLOHMANN_JSON_INCLUDE_DIR)
  set(M1104_HAS_JSON_NLOHMANN TRUE)
endif()
set(M1104_HAS_JSON FALSE)
if(M1104_ENABLE_JSON)
  # 公共核心也允许只接入应用自定义后端；内置禁用时保留明确的失败入口。
  set(M1104_HAS_JSON TRUE)
  include("${CMAKE_CURRENT_LIST_DIR}/json_sources.cmake")
  target_sources(mental1104 PRIVATE ${M1104_JSON_SOURCES})
endif()
if(M1104_HAS_JSON_RAPIDJSON)
  target_include_directories(mental1104 SYSTEM PRIVATE "${M1104_RAPIDJSON_INCLUDE_DIR}")
endif()
if(M1104_HAS_JSON_NLOHMANN)
  target_include_directories(mental1104 SYSTEM PRIVATE "${M1104_NLOHMANN_JSON_INCLUDE_DIR}")
endif()
if(M1104_HAS_JSON_CJSON)
  target_link_libraries(mental1104 PRIVATE CJSON::headers CJSON::lib)
endif()
