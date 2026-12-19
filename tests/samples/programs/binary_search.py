def binary_search(values, target):
    low = 0
    high = len(values) - 1
    while low <= high:
        middle = (low + high) // 2
        if values[middle] == target:
            return middle
        if values[middle] < target:
            low = middle + 1
        else:
            high = middle - 1
    return -1


numbers = [2, 5, 8, 12, 16, 23, 38]
for wanted in (23, 4):
    print(wanted, binary_search(numbers, wanted))
