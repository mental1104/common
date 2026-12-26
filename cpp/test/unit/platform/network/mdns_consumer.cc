#include "mental1104/platform/network/mdns.h"

int main() {
    // 使用完整服务信息，排除参数校验失败造成的假阳性。
    mental1104::network::MdnsServiceInfo service;
    service.service_type = "_demo._tcp";
    service.instance_name = "printer";
    service.identity_key = "device-1";
    service.port = 8080;

    // 未接入平台后端时，调用方必须能识别发布失败和查询无结果。
    mental1104::network::MdnsClient client;
    if (client.Publish(service)) return 1;
    if (client.FindByKey(service.service_type, service.identity_key)) return 2;
    client.Stop();
    client.Stop();
    if (client.Publish(service)) return 3;

    // 空参数同样不能产生成功结果。
    if (client.Publish(mental1104::network::MdnsServiceInfo{})) return 4;
    if (client.FindByKey("", "")) return 5;
    return 0;
}
