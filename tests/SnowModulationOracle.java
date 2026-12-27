// Independent numeric oracle. Run this source file on a local JDK without
// game or mod dependencies. The optional output contains both raw tables.
import java.io.*;
import java.security.MessageDigest;
import java.util.HexFormat;
import java.util.Random;

public final class SnowModulationOracle {
    private final int[] order;

    SnowModulationOracle(int size, long seed) {
        var random = new Random(seed);
        order = new int[size];
        for (int i=0; i<size; i++) order[i]=i;
        for (int i=0; i<size; i++) {
            int j=i+random.nextInt(size-i);
            int tmp=order[i]; order[i]=order[j]; order[j]=tmp;
        }
    }
    private int lookup(int i) { return order[i%order.length]; }
    private static double fade(double t) { return t*t*t*(t*(6*t-15)+10); }
    private static double interpolate(double t,double a,double b) { return a+t*(b-a); }

    private double dot(int ix,int iy,int iz,double x,double y,double z) {
        return switch (lookup(lookup(lookup(ix)+iy)+iz)&15) {
            case 0,12 -> x+y;
            case 1 -> y-x;
            case 2 -> x-y;
            case 3 -> -x-y;
            case 4 -> x+z;
            case 5 -> z-x;
            case 6 -> x-z;
            case 7 -> -x-z;
            case 8 -> y+z;
            case 9,13 -> z-y;
            case 10 -> y-z;
            case 11,15 -> -y-z;
            case 14 -> y-x;
            default -> throw new AssertionError();
        };
    }

    private double field(double x,double y,double z) {
        int i=(int)x,j=(int)y,k=(int)z;
        x-=i;y-=j;z-=k;
        double[] v=new double[8];
        for(int a=0;a<2;a++) for(int b=0;b<2;b++) for(int c=0;c<2;c++)
            v[a+2*b+4*c]=dot(i+a,j+b,k+c,x-a,y-b,z-c);
        for(int m=0;m<4;m++) v[m]=interpolate(fade(x),v[m*2],v[m*2+1]);
        for(int m=0;m<2;m++) v[m]=interpolate(fade(y),v[m*2],v[m*2+1]);
        return interpolate(fade(z),v[0],v[1]);
    }

    public static void main(String[] args) throws Exception {
        try (OutputStream dst=args.length==0 ? OutputStream.nullOutputStream() :
                java.nio.file.Files.newOutputStream(java.nio.file.Path.of(args[0]),java.nio.file.StandardOpenOption.CREATE_NEW)) {
            for (int n : new int[]{2,4}) {
                var broad=new SnowModulationOracle(n,0L);
                var fine=new SnowModulationOracle(n*8,1L);
                int extent=n*16;
                byte[] raw=new byte[extent*extent*extent];
                int i=0;
                long hash=0xcbf29ce484222325L;
                for(int x=0;x<extent;x++) for(int z=0;z<extent;z++) for(int y=0;y<extent;y++) {
                    double a=.5+.5*broad.field(x/16.,y/16.,z/16.);
                    double b=fine.field(x/2.,y/2.,z/2.);
                    int value=(int)((a*3.5+b*3.5)*.5*127.);
                    raw[i]=(byte)Math.max(-107,Math.min(107,value));
                    hash=(hash^(raw[i++]&255))*0x100000001b3L;
                }
                System.out.printf("%d %016x %s%n",n,hash,HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(raw)));
                dst.write(raw);
            }
        }
    }
}
