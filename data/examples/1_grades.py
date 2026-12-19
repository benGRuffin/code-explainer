scores = [91, 78, 64, 85]
total = 0

for score in scores:
    total = total + score
    if score >= 90:
        print(score, "is an A")
    elif score >= 80:
        print(score, "is a B")
    else:
        print(score, "needs work")

average = total / len(scores)
print("Average:", average)
