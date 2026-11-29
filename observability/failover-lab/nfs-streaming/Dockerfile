FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends nfs-ganesha nfs-ganesha-vfs && rm -rf /var/lib/apt/lists/*
COPY ganesha.conf /lab/ganesha.conf
RUN mkdir -p /run/ganesha /lab/videos && chown 1000:1000 /lab/videos && chmod 700 /lab/videos
ENTRYPOINT ["ganesha.nfsd","-F","-L","STDERR","-f","/lab/ganesha.conf"]
