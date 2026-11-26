// fix #9323 (stdlib §7.4 / §7.1, §26.5 rule 2, v0.359): a member the
// standard library does NOT declare on the built-in I/O classes was ACCEPTED
// on a VALUE of their type, and the program compiled with only the `internal:`
// #2434 / #3079 degrade notes — the whole statement DROPPED, exit 0.
//
// stdlib §7.4 (v0.359) declares, on the abstract `TextReader`:
//
//     public abstract method Read(): int;        // next char as int, or -1 at EOF
//     public abstract method ReadLine(): string?; // null at EOF
//     public method ReadToEnd(): string;
//     destructor;                                  // releases the underlying resource
// end TextReader;
//
// and, on the abstract `TextWriter`:
//
//     public abstract method Write(value: string);
//     public abstract method Write(value: char);
//     public method Write(value: Object);
//     public method WriteLine();
//     public method WriteLine(value: string);
//     public method WriteLine(value: Object);
//     public abstract method Flush();
//     destructor;
// end TextWriter;
//
// and stdlib §7.1 (v0.359) declares, on the abstract `Stream`, the properties
// `CanRead` / `CanWrite` / `CanSeek` / `Length` / `Position`, the methods
// `Read` / `Write` / `Flush` / `Seek` / `ReadAll` / `ReadAllAsync` and the
// async pair `ReadAsync` / `WriteAsync`.
//
// `Peek` is a `Stack` / `Queue` member (stdlib §4.16 / §4.17) and is on NONE
// of those rows, so on a receiver of any of the three types it names no
// member. §26.5 rule 2 (v0.359): "Where neither rule 1 nor this search
// supplies the name, nothing supplies it: the access names no member and is a
// compile error at the name, the diagnostic naming the receiver's static type."
//
// MEASURED on the base r30-c1 (1879b994e), `bezelc -c`: the program COMPILED
// (exit 0) with only the two `internal:` degrade notes — the unknown member
// was left UNTYPED and UNREPORTED, because the built-in classes have no user
// declaration for the ordinary member lookup to find a member in.
//
// The receiver here is a VALUE of the built-in type (`var t: TextReader :=
// Console.In;`), the shape #9323 is about; the SYNTACTIC spelling
// (`Console.In.Peek()`) has its own rows (s26_5_9401 / s26_5_9404 /
// s26_5_9702 in the conformance corpus).
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P;
import System;
import System.IO;
public class Program
  public static method Main(): int
    var t: TextReader := Console.In;
    Console.WriteLine(t.Peek());
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: no member `Peek` on type `TextReader` (§11.3, §12.1)
    var w: TextWriter := Console.Out;
    Console.WriteLine(w.Peek());
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: no member `Peek` on type `TextWriter` (§11.3, §12.1)
    return 0;
  end Main;
  public static method F(s: Stream): int
    Console.WriteLine(s.Peek());
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: no member `Peek` on type `Stream` (§11.3, §12.1)
    return 0;
  end F;
end Program;
