# Reporting a security issue

Please use [GitHub private vulnerability reporting](https://github.com/lisiqi1983/GridFurl/security/advisories/new) for suspected security issues. Include the affected release or commit, platform, API or command, expected behavior and observed impact. A minimal synthetic input is ideal. Keep sensitive inputs, credentials and private reports out of public issues and pull requests.

During the preview period, fixes target `main` and the latest release series. If practical, mention whether you can reproduce the problem on the current release.

## Handling input

- Set resource limits before processing unfamiliar files. Check dimensions and output sizes before allocating memory. Use indexed tile reads when decoding an entire array would exceed the available memory.
- The `info` command reads the header and checks the file size. A complete decode checks tile integrity. Use `verify` with the original data to check reconstruction errors.
- CRCs detect accidental damage. Use a trusted source and authenticated transport for data and binaries. For HTTP range reads, make each file version available at an immutable URL.
- The [user guide](docs/usage.md) describes memory limits and the response headers needed for remote access. The [format specification](docs/format.md) documents validation rules.

## 安全问题反馈

疑似安全问题请通过 [GitHub 私密报告](https://github.com/lisiqi1983/GridFurl/security/advisories/new)提交，注明版本、平台、复现步骤和影响。尽量用最小合成样本，避免在公开议题中上传敏感文件。处理来源不明的数据时，请先限制资源用量并核对维度。CRC 用于检测意外损坏，文件来源需另行验证。
