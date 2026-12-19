text = """the cat and the dog
and the bird"""

counts = {}
for word in text.split():
    if word in counts:
        counts[word] += 1
    else:
        counts[word] = 1

for word, count in sorted(
    counts.items(),
    key=lambda pair: (-pair[1], pair[0]),
):
    print(f"{word}: {count}")
