// QuectoC Functions demonstration: a miniature RSA calculator.
// Requires the Functions extension through Segment 3.
// Uses small, fixed classroom parameters and signed 32-bit integers.

int isPrime(int value) {
    let prime = 1;
    let divisor = 2;

    if (value < 2) {
        prime = 0;
    }
    while (divisor <= value / divisor) {
        if (value % divisor == 0) {
            prime = 0;
        }
        divisor = divisor + 1;
    }
    return prime;
}

int gcd(int a, int b) {
    while (b > 0) {
        let remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

// Repeated doubling keeps products small for this demo's moduli.
int multiplyMod(int a, int b, int modulus) {
    let result = 0;
    a = a % modulus;

    while (b > 0) {
        if (b % 2 == 1) {
            result = (result + a) % modulus;
        }
        a = (a + a) % modulus;
        b = b / 2;
    }
    return result;
}

// Exponentiation by squaring: halve the remaining exponent each time.
int powerMod(int base, int exponent, int modulus) {
    let result = 1;
    base = base % modulus;

    while (exponent > 0) {
        if (exponent % 2 == 1) {
            result = multiplyMod(result, base, modulus);
        }
        base = multiplyMod(base, base, modulus);
        exponent = exponent / 2;
    }
    return result;
}

// Extended Euclid finds the inverse used as the private exponent.
int inverseMod(int value, int modulus) {
    let oldR = modulus;
    let newR = value;
    let oldT = 0;
    let newT = 1;
    let inverse = 0;

    while (newR > 0) {
        let quotient = oldR / newR;
        let nextR = oldR - quotient * newR;
        let nextT = oldT - quotient * newT;
        oldR = newR;
        newR = nextR;
        oldT = newT;
        newT = nextT;
    }
    if (oldR == 1) {
        inverse = oldT % modulus;
        if (inverse < 0) {
            inverse = inverse + modulus;
        }
    }
    return inverse;
}

// The inner call encrypts; the outer call decrypts its result.
int roundTrip(int message, int publicKey, int privateKey, int modulus) {
    return powerMod(powerMod(message, publicKey, modulus), privateKey, modulus);
}

int countRecovered(int limit, int publicKey, int privateKey, int modulus) {
    let message = 1;
    let passed = 0;

    while (message <= limit) {
        if (roundTrip(message, publicKey, privateKey, modulus) == message) {
            passed = passed + 1;
        }
        message = message + 1;
    }
    return passed;
}

int runDemo() {
    let p = 1009;
    let q = 1013;
    let publicKey = 65537;
    let message = 4343;
    let modulus = p * q;
    let phi = (p - 1) * (q - 1);
    let valid = isPrime(p) * isPrime(q);
    let passed = 0;

    if (p == q) {
        valid = 0;
    }
    if (gcd(publicKey, phi) != 1) {
        valid = 0;
    }

    if (valid == 1) {
        let privateKey = inverseMod(publicKey, phi);
        let encrypted = powerMod(message, publicKey, modulus);
        let recovered = powerMod(encrypted, privateKey, modulus);

        print("Prime parameters accepted:");
        print(p);
        print(q);
        print("Modulus n:");
        print(modulus);
        print("Totient phi:");
        print(phi);
        print("Public exponent:");
        print(publicKey);
        print("Calculated private exponent:");
        print(privateKey);
        print("Key check: (e times d) mod phi:");
        print(multiplyMod(publicKey, privateKey, phi));
        print("Original message:");
        print(message);
        print("Encrypted message:");
        print(encrypted);
        print("Recovered message:");
        print(recovered);

        if (recovered == message) {
            print("MESSAGE RECOVERED SUCCESSFULLY");
        } else {
            print("MESSAGE RECOVERY FAILED");
        }

        passed = countRecovered(1000, publicKey, privateKey, modulus);
        print("Successful round trips among messages 1 to 1000:");
    } else {
        print("KEY PARAMETER CHECK FAILED");
        print("Successful round trips:");
    }
    return passed;
}

print("QUECTOC RSA LAB");
print(runDemo());
