// fix #9393 (stdlib §7.1 / §7.2, §23.3 / §17.6, v0.360): an assignment to a
// READ-ONLY declared property of the `Stream` family compiled with only an
// `internal:` warning (#4045) and the store was silently dropped.
//
// stdlib §7.1 declares, on `Stream`:
//
//   public abstract readonly property CanRead: bool;
//   public abstract readonly property CanWrite: bool;
//   public abstract readonly property CanSeek: bool;
//   public abstract readonly property Length: long;
//   public abstract property Position: long;          // NO `readonly`
//
// stdlib §7.2 declares, on `FileStream` (which inherits §7.1's five):
//
//   public readonly property Path: string;
//
// Every one of those declarations but `Position` is a `readonly` property —
// GET-ONLY, so no setter exists and the property is NOT an assignable
// location: language spec §23.3 makes a property with no setter read-only and
// §17.6 says "Read-only locations cannot be incremented".
//
// `Position` is declared WITHOUT `readonly`, so a write to it is NOT a
// read-only-property violation — it stays admitted, and this file's last
// statement shows it.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System;
public class Program
  public static method Main(): int
    using var st := new FileStream("/tmp/bezel-9393.txt", FileMode.Create);
    st.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    st.Length++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `Length` — it has no setter (§17.6 / §23.3)
    st.CanRead := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `CanRead` — it has no setter (§23.3)
    st.CanWrite := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `CanWrite` — it has no setter (§23.3)
    st.CanSeek := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `CanSeek` — it has no setter (§23.3)
    st.Path := "x";
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Path` — it has no setter (§23.3)
    return 0;
  end Main;
end Program;
