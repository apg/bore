from a import fetch_data, DataPipeline

def validate_input(data):
    """Check that input data is valid."""
    if data is None:
        return False
    return len(data) > 0

def process_batch(sources):
    """Process multiple data sources."""
    pipeline = DataPipeline()
    pipeline.add_step(str.strip)
    results = []
    for src in sources:
        raw = fetch_data(src)
        if validate_input(raw):
            results.append(pipeline.execute(raw))
    return results

if __name__ == "__main__":
    data = fetch_data("input.txt")
    if validate_input(data):
        print("Data is valid")
