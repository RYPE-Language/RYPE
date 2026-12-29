export type RypeArgument = string | number | bigint | null;
export type RypeResult = RypeArgument | undefined;

export interface RypeLibrary {
  /** Safe integers return as numbers. Larger signed integers return as bigints. */
  call(name: string, ...args: RypeArgument[]): RypeResult;
  /** Each string describes one public function as Name/arity. */
  exports(): string[];
  close(): void;
}

export function open(filename: string): RypeLibrary;
