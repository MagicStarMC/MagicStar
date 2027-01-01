# BDS 玩家存档检查

只读检查已停服的同一世界 db 副本。工具只输出汇总，不输出账号、物品或身份凭据。它不会修改绑定、授予权限或迁移数据。

```powershell
go test -p 4 ./...
go build -p 4 -o playerstorage.exe .
```

在隔离服用同一客户端测试，第一次存档时保留已知数量的物品，正常退出并停服备份。第二次使用已验证的微软身份进入，避免移动物品，正常退出并停服再备份。保留两个副本，不对运行中的世界直接操作。

- SelfOnly 统计只有 SelfSignedId 的索引。LinkedPairs 要求 MsaId 与 SelfSignedId 两条索引内容一致，指向存在的同一份玩家记录。
- 对原本已有双索引的档案（包括 MsaId 为离线 UUID 的情形），LinkedInventorySame 和 LinkedInventoryDifferent 分别统计映射不变、物品相同或变化的档案数。LinkedMappingChanged 表示原双索引已变化或不再完整。每对只计一次，这些计数不能证明微软认证成功。
- SelfInventorySame 和 SelfInventoryDifferent 比较两份快照中保持原映射的离线档物品。UnreferencedInventories 统计没有被已识别索引引用的背包。实测下一次重启后可能重新看到索引，不能据此删除或重分配背包。
- RetainedAfterLink 统计原来只有 SelfSignedId、后来形成双索引且 ServerId 未变的记录。ChangedAfterLink 表示形成了双索引但 ServerId 已变。
- InventorySameAfterLink 和 InventoryDifferentAfterLink 比较上述两类记录的 Inventory、Armor、Offhand 和 EnderChestInventory。两项均为零表示没有可比较的绑定，不能据此判定迁移成功。
- UnresolvedAfterLink 表示旧索引消失、发生冲突或未找到对应档案。MissingInventory 和 Invalid 表示缺少背包记录或记录不能解析。出现异常时保留原档，人工核对。
- 如果客户端重装后 SelfSignedId 改变，工具无法确认两次连接属于同一人。不能用客户端自报的 ID 或名字作为账号所有权证明。工具不检查经验、位置、权限或第三方插件数据。

## 2027-01-01 隔离服对照

BDS 1.26.60.6、LeviLamina 26.60.9、MagicStar 0.4.0-dev.multi.1，原生 RakNet 2225，仅限本机的合成客户端。同一世界每轮均停服保存并重启。A 获得 7 颗绿宝石，重进仍有 7 颗。同名 B 使用不同身份进入时物品数为 0，A 再次进入仍有 7 颗。测试客户端沿用 A 的 SelfSignedId、更换设备标识和玩家 UUID 后仍读到 7 颗。该结果仅验证原生离线档重连与隔离，未验证 2259 Android 或离线转微软账号。
