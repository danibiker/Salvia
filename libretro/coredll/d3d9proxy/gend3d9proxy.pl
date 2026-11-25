#!/usr/bin/perl
# gend3d9proxy.pl <dir include\xbox del XDK> <dir lib\xbox del XDK> <raiz de Salvia>
#
# Genera el proxy de Direct3D de los cores en DLL de la 360 (ver d3d9proxy.txt):
#   src/libretro/d3d9proxy_list.h                 lista de funciones (frontend y DLL)
#   libretro/coredll/d3d9proxy/d3d9proxy_thunks.cpp  una funcion por cada una, que
#                                                    salta a la de Salvia por la tabla
# Las funciones son:
#   - las libres (no inline) que declara d3d9.h y estan en d3d9.lib, menos las
#     de PIX y las de comprobacion de parametros, y
#   - las de d3dx9.lib y xgraphics.lib que usan los cores, listadas en
#     d3d9proxy_extra.txt.  Esas dos bibliotecas no se enlazan en la DLL: por
#     dentro tiran de funciones internas de d3d9.lib (el ensamblador de
#     microcodigo, D3D::SetTextureHeader...) que estan en los mismos objetos
#     que las del device.
use strict; use warnings;
use File::Basename qw(dirname);
my ($inc, $lib, $root) = @ARGV;
die "uso: gend3d9proxy.pl <include\\xbox> <lib\\xbox> <raiz de Salvia>\n" unless $root;

sub armap {   # simbolos publicos del indice de un .lib
	my ($f) = @_; my ($m, $h, $d);
	open my $F, '<:raw', $f or die "$f: $!"; read $F, $m, 8;
	die "$f no es un .lib\n" unless $m eq "!<arch>\n";
	read $F, $h, 60; my $size = substr($h, 48, 10) + 0; read $F, $d, $size; close $F;
	my $n = unpack('N', substr($d, 0, 4)); my @names = split /\0/, substr($d, 4 + 4 * $n);
	return map { $_ => 1 } @names[0 .. $n - 1];
}
my %d3d9 = armap("$lib/d3d9.lib");
my %other = (armap("$lib/d3dx9.lib"), armap("$lib/xgraphics.lib"));

# Prototipos: funciones con WINAPI acabadas en ';' (no inline)
sub protos {
	my ($file, $proto) = @_;
	open my $H, '<', $file or die "$file: $!"; local $/; my $t = <$H>; close $H;
	$t =~ s/\r//g; $t =~ s{/\*.*?\*/}{ }gs; $t =~ s{//[^\n]*}{}g;
	$t =~ s/^[ \t]*#[^\n]*(?:\\\n[^\n]*)*//mg;
	while ($t =~ /\bWINAPI\s+(\w+)\s*\(/g) {
		my ($name, $open, $after, $start) = ($1, pos($t) - 1, pos($t), $-[0]);
		my ($d, $i) = (1, $open + 1);
		while ($i < length($t) && $d > 0) { my $c = substr($t, $i, 1); $d++ if $c eq '('; $d-- if $c eq ')'; $i++; }
		my $params = substr($t, $open + 1, $i - $open - 2);
		my $rest = substr($t, $i, 40); $rest =~ s/^\s+//;
		my $j = $start - 1; $d = 0;
		while ($j >= 0) { my $c = substr($t, $j, 1); if ($c eq ')') { $d++ } elsif ($c eq '(') { $d-- } elsif ($d == 0 && ($c eq ';' || $c eq '{' || $c eq '}')) { last } $j--; }
		my $pre = substr($t, $j + 1, $start - $j - 1);
		pos($t) = $after;
		next unless $rest =~ /^;/;
		next if $pre =~ /INLINE|inline|static|typedef/;
		for ($pre, $params) { s/\s+/ /g; s/^\s+|\s+$//g; }
		$proto->{$name} ||= [$pre, $params];
	}
}
my (%p9, %px);
protos("$inc/d3d9.h", \%p9);
protos($_, \%px) for ("$inc/xgraphics.h", sort glob("$inc/d3dx9*.h"));

my @names = grep { $d3d9{$_} && !$other{$_} && !/^PIX|_Pix|ParameterCheck|ValidateSlot/ } keys %p9;
my %proto = %p9;
my $extraf = dirname($0) . '/d3d9proxy_extra.txt';
open my $E, '<', $extraf or die "$extraf: $!";
while (<$E>) {
	s/\r?\n$//; s/#.*//; s/^\s+|\s+$//g; next if $_ eq '';
	die "$_ (d3d9proxy_extra.txt): no esta en d3dx9.lib ni en xgraphics.lib\n" unless $other{$_};
	die "$_ (d3d9proxy_extra.txt): sin prototipo no inline en d3dx9*.h ni en xgraphics.h\n" unless $px{$_};
	$proto{$_} = $px{$_}; push @names, $_;
}
close $E;
my %u; @names = sort grep { !$u{$_}++ } @names;

my $SAL = qr/\b__(?:in|out|inout|deref|reserved|checkReturn|nullterminated)\w*(?:\s*\((?:[^()]|\([^()]*\))*\))?/;
my (@thunks, $hash);
$hash = 5381;
for my $n (@names) {
	my ($ret, $params) = @{$proto{$n}};
	$ret =~ s/$SAL//g; $params =~ s/$SAL//g;
	for ($ret, $params) { s/\s+/ /g; s/^\s+|\s+$//g; s/\s+,/,/g; }
	my @p = ($params eq '' || $params =~ /^(?:void|VOID)$/) ? () : split /\s*,\s*/, $params;
	my (@decl, @args);
	for my $k (0 .. $#p) {
		my $q = $p[$k];
		my @ids = ($q =~ /([A-Za-z_]\w*)/g);
		my @type = grep { !/^(?:CONST|const|struct|unsigned|signed|volatile)$/ } @ids;
		if ($q =~ /([A-Za-z_]\w*)\s*$/ && @type >= 2) { push @decl, $q; push @args, $1; }
		else { push @decl, "$q a$k"; push @args, "a$k"; }
	}
	my $plist = @decl ? join(', ', @decl) : 'void';
	push @thunks, "$ret WINAPI $n($plist)\n{\n\ttypedef $ret (WINAPI *fn_t)($plist);\n\treturn ((fn_t)g_d3d9proxy[D3DPX_$n])(" . join(', ', @args) . ");\n}\n";
	$hash = (($hash * 33) ^ ord($_)) & 0xFFFFFFFF for split //, "$n;";
}
my $count = scalar @names;
my $hex = sprintf '0x%08X', $hash;

sub crlf { my ($s) = @_; $s =~ s/\r?\n/\r\n/g; return $s; }
sub put { my ($f, $s) = @_; open my $O, '>:raw', $f or die "$f: $!"; print $O crlf($s); close $O; print "$f\n"; }

my $list = "/* GENERADO por libretro/coredll/d3d9proxy/gend3d9proxy.pl: no editar a mano.\n"
	. " *\n * Funciones de Direct3D (d3d9, d3dx9 y xgraphics) que Salvia presta a los\n"
	. " * cores en DLL de la 360 (ver libretro/coredll/d3d9proxy/d3d9proxy.txt).  El\n"
	. " * orden es el indice en la tabla, asi que frontend y DLL tienen que estar\n"
	. " * generados con la misma lista: D3DPX_HASH lo comprueba al cargar la DLL.\n"
	. " * Quien lo incluya tiene que haber incluido antes xtl.h, d3dx9.h y xgraphics.h. */\n"
	. "#ifndef D3D9PROXY_LIST_H\n#define D3D9PROXY_LIST_H\n\n"
	. "#define D3DPX_COUNT $count\n#define D3DPX_HASH  $hex\n\n#define D3DPX_LIST(X) \\\n"
	. join('', map { "\tX($_) \\\n" } @names) . "\t/* fin */\n\n"
	. "#define D3DPX_ENUM_ENTRY(n) D3DPX_##n,\nenum { D3DPX_LIST(D3DPX_ENUM_ENTRY) D3DPX_END };\n\n#endif\n";
put("$root/src/libretro/d3d9proxy_list.h", $list);

my $cpp = "/* GENERADO por gend3d9proxy.pl: no editar a mano (ver d3d9proxy.txt).\n *\n"
	. " * Cada funcion de Direct3D que usa un core en DLL salta a la de Salvia por\n"
	. " * g_d3d9proxy, que Salvia rellena con salvia_set_d3d9_table al cargar la DLL. */\n"
	. "#include <xtl.h>\n#include <d3dx9.h>\n#include <xgraphics.h>\n#include <d3d9proxy_list.h>\n\n"
	. "extern \"C\" {\n\nstatic void *g_d3d9proxy[D3DPX_COUNT];\n\n"
	. "/* Ordinal 101 (CORE_ORD_SALVIA_D3D9_TABLE en coredll_abi.h).  0 si la tabla no\n"
	. " * es la de esta lista. */\n"
	. "unsigned salvia_set_d3d9_table(void *const *table, unsigned count, unsigned hash)\n{\n"
	. "\tunsigned i;\n\tif (!table || count != D3DPX_COUNT || hash != D3DPX_HASH)\n\t\treturn 0;\n"
	. "\tfor (i = 0; i < count; i++)\n\t\tg_d3d9proxy[i] = table[i];\n\treturn count;\n}\n\n}\n\n"
	. join("\n", @thunks);
put("$root/libretro/coredll/d3d9proxy/d3d9proxy_thunks.cpp", $cpp);
print "$count funciones, hash $hex\n";
