import { open, type RypeLibrary } from './index.js';

const lib: RypeLibrary = open('integrations/example/target/release/Example.dll');
try {
  console.log(lib.exports());
  console.log(lib.call('Add', 20, 22));
  console.log(lib.call('Greeting', 'RYPE'));
  console.log(lib.call('Divide', 1, 0));
} finally {
  lib.close();
}
