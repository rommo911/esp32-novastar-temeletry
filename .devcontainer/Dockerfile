FROM espressif/idf:v6.1.1

RUN apt-get update && apt-get install -y --no-install-recommends g++ udev && rm -rf /var/lib/apt/lists/*
RUN git config --system --add safe.directory '*'
RUN echo "source /opt/esp/idf/export.sh > /dev/null 2>&1" >> ~/.bashrc

ENTRYPOINT ["/opt/esp/entrypoint.sh"]
CMD ["/bin/bash"]
