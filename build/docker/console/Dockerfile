FROM devkitpro/devkita64:20260219
RUN apt-get update && apt-get install -y --no-install-recommends flex bison bc libelf-dev cpio rsync build-essential python3 git
COPY install.sh /tmp/install.sh
RUN sh /tmp/install.sh
