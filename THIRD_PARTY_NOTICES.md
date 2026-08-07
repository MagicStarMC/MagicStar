# Third-Party Notices

## Sandertv/gophertunnel

MagicStar's value-free p1001 bootstrap reference packet catalog and independent reference body codec use
protocol metadata, packet ID/name, and packet schema information from:

- Repository: https://github.com/Sandertv/gophertunnel
- Git commit: `6353c49baf32edb06fb6af7a3c9c29baff9e2f6f`
- p975 release: `v1.56.0`
- p975 Git commit: `2fcb63f75180dc8e107abb43a80875bd4e202ccf`
- Metadata paths: `minecraft/protocol/info.go`, `minecraft/protocol/packet/id.go`
- Schema paths: `minecraft/protocol/packet/request_network_settings.go`,
  `minecraft/protocol/packet/network_settings.go`, `minecraft/protocol/packet/play_status.go`,
  `minecraft/protocol/packet/resource_pack_chunk_request.go`,
  `minecraft/protocol/packet/resource_pack_client_response.go`
- License: MIT

The first three schema files and the ID 8 `resource_pack_client_response.go` file are byte-identical at
the two pinned commits. The ID 84 `resource_pack_chunk_request.go` file has an explicit signedness and
IO-method difference: p975 uses a `uint32` chunk index with `io.Uint32`, while p1001 uses an `int32` chunk
index with `io.Int32`. MagicStar's codec is an independent implementation based on the schema information;
no gophertunnel implementation source code is copied. The upstream license text follows once below.

MIT License

Copyright (c) 2019 Sandertv

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
