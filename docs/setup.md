# Set up Discutere

[Overview](../README.md) · [日本語](setup.ja.md)

## Install from GitHub Releases

Choose a version on [GitHub Releases](https://github.com/LUDIARS/Discutere/releases). Under Assets, look for a binary matching your OS and CPU. If available, download it and follow that release’s instructions to unpack and start the server.

Version 1.1.0 has no attached binaries. GitHub’s automatic source archives contain neither the executable nor submodule contents. To run the current server, clone the repository as shown below.

## Build with CMake

Install Git, CMake 3.24 or later, Ninja, a C compiler, a C++20 compiler and OpenSSL 3 development files. The first configure step downloads dependencies. If you already have a clone, start at the third line from the repository root.

```sh
git clone https://github.com/LUDIARS/Discutere.git
cd Discutere
git submodule update --init --recursive lib/lorica lib/lapilli lib/canalis
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build -j2
ctest --test-dir native/build --output-on-failure
```

## Start and check the server

After building, run the executable from the repository root.

```sh
./native/build/bin/discutere-server
```

From a second terminal, check the [HTTP API](api.md) at the default address.

```sh
curl -fsS http://127.0.0.1:3110/health
```

Expect `{"status":"ok","service":"discutere"}`. In development the server skips the Gateway when no bot token is configured. Production startup requires a token. See [Discord integration](discord.md).

PDF and DOCX extraction and backup archive creation use separate processes. See [optional tool setup](commands.md).

## Configuration

Use `discutere.config.example.json` as a template for non-secret settings in `discutere.config.json`. Environment variables override the file, which overrides defaults. Excubitor injects managed secrets from Vault. Keep external collection disabled during local trials.
