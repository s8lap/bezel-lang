module LibA;

public record Tag(n: string);

public class A
  public static method Id(a: Tag): Tag => a;

  public static method Len(a: Tag): int => a.n.Length;
end A;
