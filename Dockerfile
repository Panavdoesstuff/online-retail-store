FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
        apache2 gcc make libc6-dev libcrypt-dev libmysqlclient-dev pkg-config tzdata curl \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY Makefile ./
COPY src ./src
COPY static ./static
COPY docker ./docker
RUN make && make install \
    && cp docker/apache.conf /etc/apache2/sites-available/000-default.conf \
    && a2enmod cgid headers \
    && install -d -o www-data -g www-data /run/store /var/log/store \
    && install -m 755 docker/entrypoint.sh /usr/local/bin/entrypoint.sh
ENTRYPOINT ["entrypoint.sh"]
