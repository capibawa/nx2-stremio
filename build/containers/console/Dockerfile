# console: what the console program is made with
FROM devkitpro/devkita64:20260219
RUN apt-get update && apt-get install -y --no-install-recommends flex bison bc libelf-dev cpio rsync build-essential python3 python3-pil e2fsprogs git && git config --system --add safe.directory '*'
COPY install.sh /tmp/
RUN sh /tmp/install.sh
