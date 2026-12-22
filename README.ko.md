# NexusOS

> English version: [README.md](README.md)

Rust 마이크로커널(Ring 0), Google Carbon 디바이스 드라이버(Ring 1), Go 유저스페이스 Init/게이트웨이(Ring 3)로 구성된 다언어(Polyglot) 운영체제 아키텍처입니다.

## 주요 개선 (`v0.3.0`)

- **Carbon 인터프리터 정확성**: `u32`/`i32`/`u64` 선언 폭에 맞춘 2의 보수 래핑 산술(부호 있는 오버플로 UB 제거, `crypto_primitives.carbon`이 이제 Go 참조 구현과 같은 값을 냅니다), 0으로 나누기/나머지와 범위 밖 시프트는 크래시 대신 오류, `&&`/`||` 단락 평가, 2^53 이상 정수의 정확한 비교, 중첩 호출을 포함한 `steps_executed`.
- **악성 입력 방어**: 호출 깊이 1000, 식 깊이·중첩 제한으로 스택 오버플로 대신 오류, `--max-steps` 실행 단계 제한, CLI JSON 출력 이스케이프.
- **게이트웨이 보안**: 기본 바인딩 `127.0.0.1`(`-host`로 변경), 모든 `carbon-runner` 호출 30초 타임아웃, 사용자 코드(`/api/carbon/custom`) 5천만 단계 제한.
- **성능**: 연산자·리터럴 캐싱, `shared_ptr` 복사 제거로 커널 실행 1.3~1.6배 빨라짐.

## 이전 개선 (`v0.2.0`)

- **마이크로커널 스케줄러/VFS 강화**: 단일 CPU 라운드 로빈 단일-RUNNING 불변식 보장 및 CPU 퀀텀 누적, 좀비 프로세스 회수(`SYS_REAP`), VFS 경로 순회(`..`) 차단 및 쓰기(`SYS_WRITE`), 모든 커널 JSON 응답 이스케이프 처리.
- **전 언어 통합 CI**: C++ Carbon 러너 빌드, Rust `clippy -D warnings` 및 단위 테스트(`os-kernel`, `rust-core`), Go `go vet` 및 `-race` 테스트를 Ubuntu/macOS에서 자동 검증합니다.

## 빌드 및 테스트

```sh
make test
```
