# NexusOS

> English version: [README.md](README.md)

Rust 마이크로커널(Ring 0), Google Carbon 디바이스 드라이버(Ring 1), Go 유저스페이스 Init/게이트웨이(Ring 3)로 구성된 다언어(Polyglot) 운영체제 아키텍처입니다.

## 주요 개선 (`v0.2.0`)

- **마이크로커널 스케줄러/VFS 강화**: 단일 CPU 라운드 로빈 단일-RUNNING 불변식 보장 및 CPU 퀀텀 누적, 좀비 프로세스 회수(`SYS_REAP`), VFS 경로 순회(`..`) 차단 및 쓰기(`SYS_WRITE`), 모든 커널 JSON 응답 이스케이프 처리.
- **전 언어 통합 CI**: C++ Carbon 러너 빌드, Rust `clippy -D warnings` 및 단위 테스트(`os-kernel`, `rust-core`), Go `go vet` 및 `-race` 테스트를 Ubuntu/macOS에서 자동 검증합니다.

## 빌드 및 테스트

```sh
make test
```
