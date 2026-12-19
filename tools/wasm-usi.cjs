// Node.js用の同期USI検証アダプター。各エンジンを別プロセスで起動する。
const fs = require("node:fs");
const path = require("node:path");
const readline = require("node:readline");

async function main() {
  const [, , modulePath, evalDir] = process.argv;
  const create = require(path.resolve(modulePath));
  const engine = await create({ print: (text) => console.log(text) });
  if (engine.addMessageListener) engine.addMessageListener((text) => console.log(text));
  engine.FS.mkdirTree("/eval");
  for (const file of ["nn.bin", "progress.bin"]) {
    engine.FS.writeFile("/eval/" + file, fs.readFileSync(path.join(evalDir, file)));
  }
  const lines = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
  for await (const line of lines) {
    if (line === "quit") break;
    // プロセス内の仮想ファイルシステムに読み込んだデータを使う。
    const command = line.startsWith("setoption name EvalDir value ")
      ? "setoption name EvalDir value /eval" : line;
    engine.ccall("usi_command", null, ["string"], [command]);
  }
}
main().catch((error) => {
  console.error(error.message);
  process.exitCode = 1;
});
