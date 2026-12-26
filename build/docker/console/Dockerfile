FROM devkitpro/devkita64:20260219
RUN apt-get update && apt-get install -y --no-install-recommends flex bison bc libelf-dev cpio rsync build-essential python3 git
# versions: only so that Docker installs the packages again when it changes
COPY install.sh versions /tmp/
RUN sh /tmp/install.sh
