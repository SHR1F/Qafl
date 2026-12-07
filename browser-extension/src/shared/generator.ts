export const defaultGenerator = {
  length: 20, upper: true, lower: true, digits: true, symbols: true, avoidAmbiguous: true,
};

export type GeneratorOptions = typeof defaultGenerator;

const alphabets = {
  upper: 'ABCDEFGHIJKLMNOPQRSTUVWXYZ',
  lower: 'abcdefghijklmnopqrstuvwxyz',
  digits: '0123456789',
  symbols: '!@#$%^&*()-_=+[]{};:,.?',
};

const ambiguous = /[Il1O0o]/g;

function below(size: number): number {
  const word = new Uint32Array(1);
  const limit = 2 ** 32 - 2 ** 32 % size;
  do crypto.getRandomValues(word); while (word[0] >= limit);
  return word[0] % size;
}

export function generatePassword(options: GeneratorOptions) {
  const length = Math.min(64, Math.max(8, Math.trunc(options.length) || 20));
  const groups = (Object.keys(alphabets) as (keyof typeof alphabets)[])
    .filter(key => options[key])
    .map(key => options.avoidAmbiguous ? alphabets[key].replace(ambiguous, '') : alphabets[key]);
  if (!groups.length) throw new Error('Select a character class');

  const alphabet = groups.join('');
  // Sample the whole password uniformly, rejecting candidates that omit an enabled class.
  let password: string;
  do {
    password = Array.from({ length }, () => alphabet[below(alphabet.length)]).join('');
  } while (!groups.every(group => [...password].some(character => group.includes(character))));

  // Count valid candidates by tracking which classes have appeared.
  let counts = Array<number>(1 << groups.length).fill(0);
  counts[0] = 1;
  for (let i = 0; i < length; i++) {
    const next = counts.map(() => 0);
    counts.forEach((count, mask) => groups.forEach((group, index) => {
      next[mask | (1 << index)] += count * group.length;
    }));
    counts = next;
  }
  const entropy = Math.log2(counts[counts.length - 1]);
  const strength = 1 + [36, 52, 72, 95].filter(threshold => entropy >= threshold).length;
  return { password, entropy, strength };
}

export function tokenizePassword(password: string) {
  return Array.from(password, value => ({
    value,
    kind: /[A-Za-z]/.test(value) ? 'letter' : /[0-9]/.test(value) ? 'digit' : 'symbol',
  }));
}
