def steps_to_one(n):
    steps = 0
    while True:
        if n == 1:
            break
        n = n // 2 if n % 2 == 0 else 3 * n + 1
        steps += 1
    return steps


best = max(range(1, 30), key=steps_to_one)
print(best, steps_to_one(best))
