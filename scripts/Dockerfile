# MDView 构建镜像：Debian 12 + mingw-w64 交叉编译工具链
# 作者：by Mr lin · 最后修改：2026-12-10
FROM debian:12

# 国内源：容器内必须换源，否则安装慢到不可用
RUN sed -i 's@deb.debian.org@mirrors.ustc.edu.cn@g; s@security.debian.org@mirrors.ustc.edu.cn@g' \
      /etc/apt/sources.list.d/debian.sources \
 && apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      g++ \
      g++-mingw-w64-x86-64 \
      cmake \
      ninja-build \
      zip \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
