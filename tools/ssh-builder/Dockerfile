ARG IDF_IMAGE
FROM ${IDF_IMAGE}

USER root
RUN apt-get update && apt-get install -y --no-install-recommends openssh-server util-linux openssl \
    && rm -rf /var/lib/apt/lists/* \
    && rm -f /etc/ssh/ssh_host_* \
    && useradd --create-home --shell /bin/bash builder \
    && usermod --password "$(openssl rand -hex 32 | openssl passwd -6 -stdin)" builder \
    && mkdir -p /run/sshd /etc/ssh/batdog /var/lib/batdog-ssh \
    && git config --system --add safe.directory /opt/esp/idf \
    && git config --system --add safe.directory /project

COPY sshd_config /etc/ssh/sshd_config
COPY entrypoint.sh /usr/local/sbin/batdog-sshd
COPY run-command.sh /usr/local/bin/batdog-command
# Git on Windows may check out scripts with CRLF. Normalize the image copies.
RUN sed -i 's/\r$//' /usr/local/sbin/batdog-sshd /usr/local/bin/batdog-command /etc/ssh/sshd_config \
    && chmod 755 /usr/local/sbin/batdog-sshd /usr/local/bin/batdog-command \
    && chmod 755 /home/builder \
    && chmod 700 /var/lib/batdog-ssh

EXPOSE 2222
ENTRYPOINT ["/usr/local/sbin/batdog-sshd"]
