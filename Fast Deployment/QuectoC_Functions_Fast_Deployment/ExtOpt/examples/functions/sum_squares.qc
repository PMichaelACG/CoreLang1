int square(int x) {
    return x * x;
}
int sumSquares(int a, int b) {
    let left = square(a);
    let right = square(b);
    return left + right;
}
let input = 3;
let result = sumSquares(input, 4);
print(result);
