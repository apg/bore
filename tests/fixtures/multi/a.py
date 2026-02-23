import os
from collections import OrderedDict

def fetch_data(source):
    """Retrieve data from a source."""
    if not os.path.exists(source):
        return None
    with open(source) as f:
        return f.read()

def transform_data(raw):
    """Transform raw data into structured form."""
    lines = raw.strip().split('\n')
    result = OrderedDict()
    for line in lines:
        key, _, value = line.partition('=')
        result[key.strip()] = value.strip()
    return result

class DataPipeline:
    def __init__(self):
        self.steps = []

    def add_step(self, func):
        self.steps.append(func)

    def execute(self, data):
        for step in self.steps:
            data = step(data)
        return data
