package com.mycompany.foxlift;

import java.awt.AlphaComposite;
import java.awt.BasicStroke;
import java.awt.BorderLayout;
import java.awt.Color;
import java.awt.Composite;
import java.awt.Dimension;
import java.awt.FlowLayout;
import java.awt.Font;
import java.awt.GradientPaint;
import java.awt.Graphics;
import java.awt.Graphics2D;
import java.awt.GridLayout;
import java.awt.RenderingHints;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.net.ServerSocket;
import java.net.Socket;
import java.time.LocalDate;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CopyOnWriteArrayList;
import javax.swing.BorderFactory;
import javax.swing.JButton;
import javax.swing.JComboBox;
import javax.swing.JFrame;
import javax.swing.JLabel;
import javax.swing.JOptionPane;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JTable;
import javax.swing.JTextArea;
import javax.swing.SwingUtilities;
import javax.swing.Timer;
import javax.swing.table.DefaultTableModel;

public class InterfazServidor extends JFrame {

    private static final int PUERTO = 5000;
    private static final DateTimeFormatter FORMATO_FECHA = DateTimeFormatter.ofPattern("dd/MM/yyyy");
    private static final DateTimeFormatter FORMATO_HORA = DateTimeFormatter.ofPattern("HH:mm:ss");

    private final SimuladorSensor simulador;
    private final RegistroObjeto registro;
    private final ClasificadorCanica clasificador;
    private final LectorBluetooth lectorBluetooth = new LectorBluetooth();

    private final Object lockPersistencia = new Object();
    private final List<OndaSonar> ondasSonarS1 = new CopyOnWriteArrayList<>();

    private ServerSocket servidorSocket;
    private volatile boolean servidorActivo;
    private volatile boolean modoEscapeActivo;

    // Estado en vivo del escáner / telemetría de Orquita
    private volatile String modoOrquita = "MAN";
    private volatile long distS1 = -1;
    private volatile long distS2 = -1;
    private volatile long distActiva = -1;
    private volatile String sensorActivo = "NINGUNO";
    private volatile String estadoOrquita = "INICIO";
    private volatile int capturasReportadas = 0;
    private volatile double anguloBarrido = 0.0;
    private volatile boolean direccionBarridoIzq = true;
    private volatile String ultimoEvento = "Esperando señal...";

    private long ultimaOndaS1Ms = 0;
    private long ultimoValorOndaS1 = -1;
    private Timer timerSonar;

    // =====================================================
    // COMPONENTES DE INTERFAZ
    // =====================================================

    private PanelRadarOrquita panelRadar;

    private JLabel lblEstadoServidor;
    private JLabel lblEstadoSensor;
    private JLabel lblDistancia;
    private JLabel lblTotal;
    private JLabel lblEstadoBluetooth;
    private JLabel lblDetalleSensores;

    private JTable tablaObjetos;
    private DefaultTableModel modeloTabla;
    private JTextArea areaLog;

    private JButton btnSimular;
    private JButton btnLimpiar;

    private JComboBox<String> comboPuertosBluetooth;
    private JButton btnBuscarBluetooth;
    private JButton btnConectarBluetooth;
    private JButton btnDesconectarBluetooth;
    private JButton btnEncenderArduino;
    private JButton btnApagarArduino;
    private JButton btnProbarSensor2;
    private JButton btnBarridoAmplio;

    // =====================================================
    // CONSTRUCTOR
    // =====================================================

    public InterfazServidor() {
        this.simulador = new SimuladorSensor();
        this.registro = new RegistroObjeto();
        this.clasificador = new ClasificadorCanica();
        this.modoEscapeActivo = false;

        configurarClasificador();
        configurarVentana();
        crearInterfaz();
        iniciarTimerSonar();
        actualizarCantidadDesdeArchivo();
    }

    private void configurarClasificador() {
        this.clasificador.setDecisionListener((decision, caracteristicas, distanciaCm, origen) -> {
            String cmd;
            switch (decision) {
                case CANICA:
                    cmd = "CMD:CAPTURAR_CANICA";
                    break;
                case APROXIMAR:
                    cmd = "CMD:APROXIMAR";
                    break;
                case PARED:
                    cmd = "CMD:ESQUIVAR_PARED";
                    break;
                case BUSCAR:
                default:
                    cmd = "CMD:BUSCAR";
                    break;
            }

            // Si la conexión activa es lectorBluetooth, reenvía el comando por ahí para no abrir dos puertos
            if (lectorBluetooth.estaConectado()) {
                lectorBluetooth.enviar(cmd);
            } else {
                clasificador.enviarComandoArduino(cmd);
            }

            agregarLog(String.format(
                    Locale.US,
                    "Clasificador [%s] -> %s (%.1f cm) => %s",
                    origen,
                    decision,
                    distanciaCm,
                    cmd
            ));
        });
    }

    // =====================================================
    // CONFIGURAR VENTANA Y PANELES
    // =====================================================

    private void configurarVentana() {
        setTitle("FoxLift - Escáner Sonar y Control Orquita");
        setSize(980, 750);
        setLocationRelativeTo(null);
        setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        setLayout(new BorderLayout(10, 10));
    }

    private JPanel crearPanelSuperiorEscaner() {
        JPanel contenedor = new JPanel(new BorderLayout(8, 6));
        contenedor.setBorder(BorderFactory.createEmptyBorder(6, 8, 0, 8));

        panelRadar = new PanelRadarOrquita();
        panelRadar.setPreferredSize(new Dimension(0, 245));
        contenedor.add(panelRadar, BorderLayout.CENTER);

        JPanel panelInfo = new JPanel(new GridLayout(2, 3, 10, 4));
        panelInfo.setBorder(BorderFactory.createTitledBorder("Lectura en vivo y estado del sistema"));

        lblEstadoServidor = new JLabel("Servidor: detenido");
        lblEstadoSensor = new JLabel("Sensor: esperando");
        lblDistancia = new JLabel("Distancia activa: -- cm");
        lblDetalleSensores = new JLabel("S1: -- cm | S2: -- cm | Sensor: NINGUNO");
        lblTotal = new JLabel("Registros: 0");
        JLabel lblSeguridad = new JLabel("Captura segura: 5 a 9 cm (estable)");

        panelInfo.add(lblEstadoServidor);
        panelInfo.add(lblEstadoSensor);
        panelInfo.add(lblDistancia);
        panelInfo.add(lblDetalleSensores);
        panelInfo.add(lblSeguridad);
        panelInfo.add(lblTotal);

        contenedor.add(panelInfo, BorderLayout.SOUTH);
        return contenedor;
    }

    private JPanel crearPanelBluetooth() {
        JPanel panel = new JPanel(new FlowLayout(FlowLayout.CENTER, 6, 6));
        panel.setBorder(BorderFactory.createTitledBorder("Control Bluetooth - Orquita"));

        comboPuertosBluetooth = new JComboBox<>();
        comboPuertosBluetooth.setPreferredSize(new Dimension(170, 26));
        btnBuscarBluetooth = new JButton("Buscar");
        btnConectarBluetooth = new JButton("Conectar");
        btnDesconectarBluetooth = new JButton("Desconectar");
        btnEncenderArduino = new JButton("Modo AUTO (A)");
        btnApagarArduino = new JButton("Modo MAN (M)");
        btnProbarSensor2 = new JButton("Probar S2 (T)");
        btnBarridoAmplio = new JButton("Barrido (W)");
        lblEstadoBluetooth = new JLabel("Bluetooth: desconectado");

        btnBuscarBluetooth.addActionListener(e -> buscarPuertosBluetooth());
        btnConectarBluetooth.addActionListener(e -> conectarBluetooth());
        btnDesconectarBluetooth.addActionListener(e -> desconectarBluetooth());
        btnEncenderArduino.addActionListener(e -> activarModoAutonomoOrquita());
        btnApagarArduino.addActionListener(e -> desactivarModoAutonomoOrquita());
        btnProbarSensor2.addActionListener(e -> enviarComandoArduino("T"));
        btnBarridoAmplio.addActionListener(e -> enviarComandoArduino("W"));

        panel.add(new JLabel("Puerto:"));
        panel.add(comboPuertosBluetooth);
        panel.add(btnBuscarBluetooth);
        panel.add(btnConectarBluetooth);
        panel.add(btnDesconectarBluetooth);
        panel.add(btnEncenderArduino);
        panel.add(btnApagarArduino);
        panel.add(btnProbarSensor2);
        panel.add(btnBarridoAmplio);
        panel.add(lblEstadoBluetooth);

        establecerEstadoControlesBluetooth(false);
        buscarPuertosBluetooth();

        return panel;
    }

    private void crearInterfaz() {
        add(crearPanelSuperiorEscaner(), BorderLayout.NORTH);

        modeloTabla = new DefaultTableModel(
                new Object[]{
                    "ID", "Fecha", "Hora", "Sensor", "S1 (cm)", "S2 (cm)", "Distancia", "Estado / Seguridad", "Clasificación"
                }, 0) {
            @Override
            public boolean isCellEditable(int row, int column) {
                return false;
            }
        };

        tablaObjetos = new JTable(modeloTabla);
        JScrollPane scrollTabla = new JScrollPane(tablaObjetos);
        scrollTabla.setBorder(BorderFactory.createTitledBorder("Registro de detecciones y capturas de Orquita"));
        add(scrollTabla, BorderLayout.CENTER);

        areaLog = new JTextArea();
        areaLog.setEditable(false);
        areaLog.setRows(6);
        JScrollPane scrollLog = new JScrollPane(areaLog);
        scrollLog.setBorder(BorderFactory.createTitledBorder("Log de eventos y telemetría"));

        btnSimular = new JButton("Simular detección");
        btnLimpiar = new JButton("Limpiar tabla");

        btnSimular.addActionListener(e -> {
            agregarLog("Solicitando medición al sensor...");
            simulador.enviarMedicion();
        });

        btnLimpiar.addActionListener(e -> {
            modeloTabla.setRowCount(0);
            agregarLog("Tabla limpiada.");
        });

        JPanel panelBotones = new JPanel(new FlowLayout(FlowLayout.CENTER));
        panelBotones.add(btnSimular);
        panelBotones.add(btnLimpiar);

        JPanel panelSur = new JPanel(new BorderLayout(0, 4));
        panelSur.add(crearPanelBluetooth(), BorderLayout.NORTH);
        panelSur.add(scrollLog, BorderLayout.CENTER);
        panelSur.add(panelBotones, BorderLayout.SOUTH);

        add(panelSur, BorderLayout.SOUTH);
    }

    private void iniciarTimerSonar() {
        if (timerSonar != null) {
            return;
        }
        timerSonar = new Timer(35, e -> {
            boolean hayCambios = false;
            for (OndaSonar onda : ondasSonarS1) {
                onda.avanzar();
                hayCambios = true;
                if (onda.terminada()) {
                    ondasSonarS1.remove(onda);
                }
            }
            if (hayCambios && panelRadar != null) {
                panelRadar.repaint();
            }
        });
        timerSonar.start();
    }

    private void detenerTimerSonar() {
        if (timerSonar != null) {
            timerSonar.stop();
            timerSonar = null;
        }
        ondasSonarS1.clear();
    }

    // =====================================================
    // CONTROL BLUETOOTH Y CLASIFICADOR
    // =====================================================

    private void buscarPuertosBluetooth() {
        comboPuertosBluetooth.removeAllItems();
        List<String> puertos = LectorBluetooth.detectarPuertos();

        for (String puerto : puertos) {
            comboPuertosBluetooth.addItem(puerto);
        }

        if (puertos.isEmpty()) {
            agregarLog("No se encontraron puertos COM.");
        } else {
            agregarLog("Puertos seriales encontrados: " + puertos.size());
        }
    }

    private void conectarBluetooth() {
        String seleccionado = (String) comboPuertosBluetooth.getSelectedItem();

        if (seleccionado == null || seleccionado.isBlank()) {
            agregarLog("Seleccioná un puerto Bluetooth.");
            return;
        }

        String nombrePuerto = seleccionado.split(" - ")[0].trim();

        establecerEstadoControlesBluetooth(false);
        actualizarEstadoBluetooth("Bluetooth: conectando y verificando " + nombrePuerto + "...");
        agregarLog("Fase 1: estableciendo y verificando conexión en " + nombrePuerto + "...");

        Thread hiloConexion = new Thread(() -> {
            boolean estable = lectorBluetooth.iniciar(
                    nombrePuerto,
                    this::procesarMensajeBluetooth,
                    this::procesarEstadoBluetooth
            );

            SwingUtilities.invokeLater(() -> {
                if (estable) {
                    establecerEstadoControlesBluetooth(true);
                    actualizarEstadoBluetooth("Bluetooth: conectado estable (" + nombrePuerto + ")");
                    agregarLog("Conexión estable confirmada en " + nombrePuerto + ". Ya podés enviar órdenes.");
                } else {
                    establecerEstadoControlesBluetooth(false);
                    agregarLog("No se pudo establecer una conexión estable en " + nombrePuerto + ".");
                    JOptionPane.showMessageDialog(
                            this,
                            "No se pudo establecer una conexión estable con el puerto Bluetooth.\nVerificá que esté emparejado, que sea el puerto saliente del HC-06 y que ningún otro programa lo use.",
                            "Error Bluetooth",
                            JOptionPane.ERROR_MESSAGE
                    );
                }
            });
        }, "Conexion-Bluetooth");

        hiloConexion.setDaemon(true);
        hiloConexion.start();
    }

    private void activarModoAutonomoOrquita() {
        if (!lectorBluetooth.estaConectado()) {
            agregarLog("La conexión aún no está establecida o estable para enviar comandos.");
            return;
        }
        lectorBluetooth.enviar("A");
        lectorBluetooth.enviar("CMD:JAVA_AUTONOMO_ON");
        agregarLog("Modo autónomo activado ('A' + CMD:JAVA_AUTONOMO_ON).");
    }

    private void desactivarModoAutonomoOrquita() {
        if (!lectorBluetooth.estaConectado()) {
            agregarLog("La conexión aún no está establecida o estable para enviar comandos.");
            return;
        }
        lectorBluetooth.enviar("CMD:JAVA_AUTONOMO_OFF");
        lectorBluetooth.enviar("M");
        agregarLog("Modo manual activado (CMD:JAVA_AUTONOMO_OFF + 'M').");
    }

    private void procesarMensajeBluetooth(String mensaje) {
        if (mensaje == null || mensaje.isBlank()) {
            return;
        }

        if (mensaje.startsWith("TELEMETRIA;")) {
            procesarTelemetria(mensaje);
            return;
        }

        if (mensaje.startsWith("EVENTO;")) {
            procesarEvento(mensaje);
            return;
        }

        if (mensaje.startsWith("REGISTRO;")) {
            procesarRegistroBluetooth(mensaje);
            return;
        }

        agregarLog("BLUETOOTH: [" + mensaje + "]");

        if ("MODO_AUTONOMO_ON".equals(mensaje) || "JAVA_AUTONOMO_ON".equals(mensaje)) {
            modoOrquita = "AUTO";
            estadoOrquita = "MODO_AUTONOMO";
            actualizarEstadoBluetooth("Orquita: MODO AUTÓNOMO");
            panelRadar.repaint();
        } else if ("MODO_MANUAL_ON".equals(mensaje) || "MODO_AUTONOMO_OFF".equals(mensaje) || "JAVA_AUTONOMO_OFF".equals(mensaje)) {
            modoOrquita = "MAN";
            actualizarEstadoBluetooth("Orquita: MODO MANUAL");
            panelRadar.repaint();
        } else if ("CAPTURA_COMPLETADA".equals(mensaje)) {
            double d = distActiva > 0 ? distActiva : 8.0;
            registrarCapturaOrquita(d, sensorActivo, distS1, distS2, "CAPTURA_SEGURA", "CANICA_CAPTURADA");
        } else if (mensaje.startsWith("OBJETO:")) {
            procesarLecturaBluetooth(mensaje);
        }
    }

    private void procesarTelemetria(String linea) {
        String[] partes = linea.split(";");
        for (int i = 1; i < partes.length; i++) {
            int idx = partes[i].indexOf(':');
            if (idx <= 0) continue;
            String clave = partes[i].substring(0, idx).trim();
            String valor = partes[i].substring(idx + 1).trim();

            switch (clave) {
                case "MODO":
                    modoOrquita = valor;
                    break;
                case "S1":
                    distS1 = parsearLongSeguro(valor, -1);
                    break;
                case "S2":
                    distS2 = parsearLongSeguro(valor, -1);
                    break;
                case "DIST":
                    distActiva = parsearLongSeguro(valor, -1);
                    break;
                case "SENSOR":
                    sensorActivo = valor;
                    break;
                case "CAPTURAS":
                    capturasReportadas = (int) parsearLongSeguro(valor, capturasReportadas);
                    break;
                case "ESTADO":
                    estadoOrquita = valor;
                    break;
                default:
                    break;
            }
        }

        registrarOndaSonarS1SiCorresponde();
        actualizarAnguloEscaneoSegunEstado();

        SwingUtilities.invokeLater(() -> {
            if (distActiva > 0) {
                lblDistancia.setText(String.format(Locale.US, "Distancia activa: %d cm", distActiva));
            } else {
                lblDistancia.setText("Distancia activa: sin eco");
            }

            String textoS1 = distS1 > 0 ? distS1 + " cm" : "--";
            String textoS2 = distS2 > 0 ? distS2 + " cm" : "--";
            lblDetalleSensores.setText("S1: " + textoS1 + " | S2: " + textoS2 + " | Sensor: " + sensorActivo);
            lblEstadoSensor.setText("Estado: " + estadoOrquita + " (" + modoOrquita + ")");
            panelRadar.repaint();
        });
    }

    private void registrarOndaSonarS1SiCorresponde() {
        if (distS1 > 0) {
            long ahora = System.currentTimeMillis();
            boolean cambioLectura = (distS1 != ultimoValorOndaS1);
            if (cambioLectura || (ahora - ultimaOndaS1Ms) >= 520) {
                ondasSonarS1.add(new OndaSonar(distS1, anguloBarrido));
                ultimoValorOndaS1 = distS1;
                ultimaOndaS1Ms = ahora;
            }
        } else {
            ultimoValorOndaS1 = -1;
        }
    }

    private void procesarEvento(String linea) {
        String[] partes = linea.split(";", 3);
        String categoria = partes.length > 1 ? partes[1].trim() : "EVENTO";
        String detalle = partes.length > 2 ? partes[2].trim() : "";
        ultimoEvento = categoria + ": " + detalle;

        agregarLog("[" + categoria + "] " + detalle);

        if ("BARRIDO".equals(categoria)) {
            if (detalle.contains("IZQ:")) {
                anguloBarrido = -40.0;
            } else if (detalle.contains("DER:")) {
                anguloBarrido = 40.0;
            } else {
                anguloBarrido = 0.0;
            }
            panelRadar.repaint();
        } else if ("SENSOR2".equals(categoria)) {
            actualizarEstadoSensor("Prueba Sensor 2 -> " + detalle);
            panelRadar.repaint();
        } else if ("CAPTURA".equals(categoria) && detalle.startsWith("CANCELADA")) {
            agregarLog("Captura bloqueada por seguridad: lectura inestable o fuera de rango.");
        }
    }

    private void procesarRegistroBluetooth(String linea) {
        long distReg = distActiva;
        String sensorReg = sensorActivo;

        String[] partes = linea.split(";");
        for (int i = 1; i < partes.length; i++) {
            int idx = partes[i].indexOf(':');
            if (idx <= 0) continue;
            String clave = partes[i].substring(0, idx).trim();
            String valor = partes[i].substring(idx + 1).trim();

            if ("DIST".equals(clave)) {
                distReg = parsearLongSeguro(valor, distReg);
            } else if ("SENSOR".equals(clave)) {
                sensorReg = valor;
            }
        }

        double distanciaDouble = distReg > 0 ? distReg : 8.0;
        registrarCapturaOrquita(distanciaDouble, sensorReg, distS1, distS2, "SEGURA_CONFIRMADA", "CANICA_CAPTURADA");
    }

    private void actualizarAnguloEscaneoSegunEstado() {
        if ("BARRIDO_LATERAL_AMPLIO".equals(estadoOrquita) || "REORIENTANDO_IZQ".equals(estadoOrquita)) {
            anguloBarrido = direccionBarridoIzq ? -38.0 : 38.0;
        } else if ("REORIENTANDO_DER".equals(estadoOrquita)) {
            anguloBarrido = 38.0;
        } else if ("BUSCANDO_AMPLIO".equals(estadoOrquita)) {
            anguloBarrido += direccionBarridoIzq ? -10.0 : 10.0;
            if (anguloBarrido <= -42.0) {
                anguloBarrido = -42.0;
                direccionBarridoIzq = false;
            } else if (anguloBarrido >= 42.0) {
                anguloBarrido = 42.0;
                direccionBarridoIzq = true;
            }
        } else {
            anguloBarrido = 0.0;
        }
    }

    private long parsearLongSeguro(String texto, long defecto) {
        try {
            return Long.parseLong(texto.trim());
        } catch (Exception e) {
            return defecto;
        }
    }

    private void procesarEstadoBluetooth(String estado) {
        SwingUtilities.invokeLater(() -> {
            if (estado.startsWith("CONECTANDO:")) {
                lblEstadoBluetooth.setText("Bluetooth: verificando enlace...");
            } else if (estado.startsWith("CONECTADO_ESTABLE:")) {
                establecerEstadoControlesBluetooth(true);
                lblEstadoBluetooth.setText("Bluetooth: conectado estable (" + estado.substring("CONECTADO_ESTABLE:".length()) + ")");
            } else if (estado.startsWith("ERROR:")) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: error");
                agregarLog("ERROR BLUETOOTH: " + estado);
            } else if (estado.startsWith("DESCONECTADO_INESPERADO")) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: desconexión inesperada");
                agregarLog("ALERTA: Se perdió la conexión Bluetooth con el robot (" + estado + ").");
            } else if ("DESCONECTADO".equals(estado)) {
                establecerEstadoControlesBluetooth(false);
                lblEstadoBluetooth.setText("Bluetooth: desconectado");
            }
        });
    }

    private void desconectarBluetooth() {
        lectorBluetooth.detener();
        establecerEstadoControlesBluetooth(false);
        actualizarEstadoBluetooth("Bluetooth: desconectado");
        agregarLog("Conexión Bluetooth cerrada.");
    }

    private void enviarComandoArduino(String comando) {
        if (!lectorBluetooth.estaConectado()) {
            agregarLog("La conexión aún no está establecida o estable para enviar comandos.");
            return;
        }

        if (lectorBluetooth.enviar(comando)) {
            agregarLog("Comando '" + comando + "' enviado al Arduino.");
        } else {
            agregarLog("Error enviando comando '" + comando + "' al Arduino.");
        }
    }

    private void establecerEstadoControlesBluetooth(boolean conectado) {
        SwingUtilities.invokeLater(() -> {
            btnBuscarBluetooth.setEnabled(!conectado);
            btnConectarBluetooth.setEnabled(!conectado);
            btnDesconectarBluetooth.setEnabled(conectado);
            btnEncenderArduino.setEnabled(conectado);
            btnApagarArduino.setEnabled(conectado);
            btnProbarSensor2.setEnabled(conectado);
            btnBarridoAmplio.setEnabled(conectado);
        });
    }

    private void procesarLecturaBluetooth(String mensaje) {
        try {
            String valor = mensaje.substring("OBJETO:".length()).trim();
            double distancia = Double.parseDouble(valor);

            if (!Double.isFinite(distancia) || distancia < 3.0 || distancia > 45.0) {
                agregarLog("Lectura Bluetooth descartada por rango: " + distancia);
                return;
            }

            distActiva = Math.round(distancia);
            actualizarDistancia(distancia);
            actualizarEstadoSensor("Sensor Bluetooth: lectura recibida");
            panelRadar.repaint();
            agregarLog(String.format(Locale.US, "Lectura Bluetooth recibida: %.2f cm", distancia));

        } catch (Exception e) {
            agregarLog("Error procesando lectura Bluetooth: " + e.getMessage());
        }
    }

    // =====================================================
    // SERVIDOR TCP Y MEDICIONES
    // =====================================================

    public void iniciarServidor() {
        if (servidorActivo) {
            return;
        }

        servidorActivo = true;
        Thread hiloServidor = new Thread(this::ejecutarServidor, "Servidor-TCP");
        hiloServidor.start();
    }

    private void ejecutarServidor() {
        try {
            servidorSocket = new ServerSocket(PUERTO);
            agregarLog("Servidor TCP iniciado en puerto " + PUERTO + ".");
            actualizarEstadoServidor("Servidor: activo");

            while (servidorActivo) {
                Socket socket = servidorSocket.accept();
                agregarLog("Cliente conectado: " + socket.getInetAddress());

                Thread hiloCliente = new Thread(() -> atenderCliente(socket), "Cliente-Orquita");
                hiloCliente.start();
            }
        } catch (Exception e) {
            if (servidorActivo) {
                agregarLog("Error del servidor: " + e.getMessage());
            }
        }
    }

    private void atenderCliente(Socket socket) {
        try (BufferedReader entrada = new BufferedReader(
                new InputStreamReader(socket.getInputStream()))) {

            String mensaje;
            while ((mensaje = entrada.readLine()) != null) {
                procesarMedicion(mensaje);
            }
        } catch (Exception e) {
            agregarLog("Error atendiendo cliente: " + e.getMessage());
        } finally {
            try {
                socket.close();
            } catch (Exception ignored) {
            }
            agregarLog("Cliente desconectado.");
            actualizarEstadoSensor("Sensor: desconectado");
        }
    }

    private void procesarMedicion(String mensaje) {
        if (mensaje == null || !mensaje.startsWith("DISTANCIA:")) {
            agregarLog("Mensaje desconocido o vacío recibido.");
            return;
        }

        try {
            String[] partes = mensaje.split(";");
            if (partes.length < 5) {
                throw new IllegalArgumentException("Mensaje incompleto.");
            }

            double distancia = Double.parseDouble(partes[0].split(":")[1].trim());
            double diametro = Double.parseDouble(partes[1].split(":")[1].trim());
            double peso = Double.parseDouble(partes[2].split(":")[1].trim());
            double redondez = Double.parseDouble(partes[3].split(":")[1].trim());
            double densidad = Double.parseDouble(partes[4].split(":")[1].trim());

            if (!Double.isFinite(distancia) || !Double.isFinite(diametro)
                    || !Double.isFinite(peso) || !Double.isFinite(redondez)
                    || !Double.isFinite(densidad)) {
                throw new IllegalArgumentException("Valores numéricos inválidos.");
            }

            distActiva = Math.round(distancia);
            actualizarDistancia(distancia);
            actualizarEstadoSensor("Sensor: medición recibida");
            panelRadar.repaint();
            agregarLog(String.format(Locale.US, "Medición recibida: %.2f cm", distancia));

            if (distancia <= simulador.getDistanciaDeteccion()) {
                CaracteristicasObjeto objeto = new CaracteristicasObjeto(diametro, peso, redondez, densidad);
                String clasificacion = clasificador.clasificar(objeto);
                double[] salida = clasificador.obtenerSalida(objeto);

                agregarLog(String.format(
                        Locale.US,
                        "RED NEURONAL -> CANICA: %.4f | NO CANICA: %.4f | CLASIFICACIÓN: %s",
                        salida[0], salida[1], clasificacion
                ));

                if ("AUTO".equalsIgnoreCase(modoOrquita)) {
                    clasificador.evaluarYEnviarOrden(objeto, distancia);
                }

                String seguridad = (distancia >= 5.0 && distancia <= 9.0)
                        ? "VENTANA_CAPTURA_SEGURA"
                        : "DETECCION_APROX";
                registrarCapturaOrquita(distancia, sensorActivo, distS1, distS2, seguridad, clasificacion);
            } else {
                agregarLog("No se detectó ningún objeto dentro del rango.");
            }

        } catch (Exception e) {
            agregarLog("ERROR procesando medición: " + e.getMessage());
        }
    }

    // =====================================================
    // PERSISTENCIA MEJORADA Y MODO ESCAPE
    // =====================================================

    private void registrarCapturaOrquita(
            double distancia,
            String sensor,
            long s1,
            long s2,
            String estadoSeguridad,
            String clasificacion) {

        synchronized (lockPersistencia) {
            try {
                String etiquetaRegistro = clasificacion + " [" + sensor + " | " + estadoSeguridad + "]";
                int id = registro.guardarObjeto(distancia, etiquetaRegistro);

                agregarFilaDetallada(id, distancia, sensor, s1, s2, estadoSeguridad, clasificacion);
                actualizarCantidadDesdeArchivo();
                agregarLog(String.format(
                        Locale.US,
                        "REGISTRO #%d -> %.2f cm | Sensor: %s | S1: %s | S2: %s | %s",
                        id,
                        distancia,
                        sensor,
                        s1 > 0 ? s1 + " cm" : "--",
                        s2 > 0 ? s2 + " cm" : "--",
                        estadoSeguridad
                ));
            } catch (Exception e) {
                agregarLog("ERROR guardando lectura: " + e.getMessage());
            }
        }
    }

    private void agregarFilaDetallada(
            int id,
            double distancia,
            String sensor,
            long s1,
            long s2,
            String estadoSeguridad,
            String clasificacion) {

        String fecha = LocalDate.now().format(FORMATO_FECHA);
        String hora = LocalTime.now().format(FORMATO_HORA);
        String textoS1 = s1 > 0 ? s1 + " cm" : "--";
        String textoS2 = s2 > 0 ? s2 + " cm" : "--";

        SwingUtilities.invokeLater(() -> modeloTabla.addRow(new Object[]{
                id,
                fecha,
                hora,
                sensor,
                textoS1,
                textoS2,
                String.format(Locale.US, "%.2f cm", distancia),
                estadoSeguridad,
                clasificacion
        }));
    }

    private void actualizarCantidadDesdeArchivo() {
        int cantidad;
        synchronized (lockPersistencia) {
            cantidad = registro.contarRegistros();
        }

        SwingUtilities.invokeLater(() -> lblTotal.setText("Registros: " + cantidad));
    }

    public void modoEscape() {
        if (modoEscapeActivo) {
            return;
        }
        modoEscapeActivo = true;

        SwingUtilities.invokeLater(() -> {
            agregarLog("=================================");
            agregarLog("MODO ESCAPE DISPONIBLE (3 registros en estomago.txt)");
            agregarLog("=================================");

            JOptionPane.showMessageDialog(
                    this,
                    "¡ATENCIÓN!\n\nSe detectaron 3 registros válidos en estomago.txt.\nPUEDE ACTIVARSE EL MODO ESCAPE.",
                    "Modo Escape",
                    JOptionPane.WARNING_MESSAGE
            );
        });
    }

    // =====================================================
    // PANEL SUPERIOR DE RADAR / SONAR LIMPIO
    // =====================================================

    private static class OndaSonar {
        final long distanciaCm;
        final double anguloDeg;
        double progreso = 0.0;

        OndaSonar(long distanciaCm, double anguloDeg) {
            this.distanciaCm = Math.max(2, Math.min(40, distanciaCm));
            this.anguloDeg = anguloDeg;
        }

        void avanzar() {
            progreso += 0.045;
        }

        boolean terminada() {
            return progreso >= 1.25;
        }
    }

    private class PanelRadarOrquita extends JPanel {

        private static final Color BG_OSCURO = new Color(10, 16, 24);
        private static final Color GRID_LINEA = new Color(28, 44, 64);
        private static final Color TEXTO_SUAVE = new Color(148, 163, 184);
        private static final Color SONAR_TEAL = new Color(45, 212, 191);
        private static final Color HAZ_AZUL = new Color(56, 189, 248);
        private static final Color SENSOR2_AMBAR = new Color(250, 204, 21);
        private static final Color SEGURO_VERDE = new Color(52, 211, 153);
        private static final Color ALERTA_ROJO = new Color(248, 113, 113);

        @Override
        protected void paintComponent(Graphics g) {
            super.paintComponent(g);
            Graphics2D g2 = (Graphics2D) g.create();
            g2.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);

            int w = getWidth();
            int h = getHeight();
            int maxCm = 40;

            g2.setColor(BG_OSCURO);
            g2.fillRect(0, 0, w, h);

            g2.setColor(Color.WHITE);
            g2.setFont(new Font("SansSerif", Font.BOLD, 13));
            g2.drawString("SONAR ULTRASÓNICO S1 — ORQUITA", 14, 20);

            g2.setColor(TEXTO_SUAVE);
            g2.setFont(new Font("SansSerif", Font.PLAIN, 11));
            g2.drawString(
                    "Modo: " + modoOrquita + "  |  Estado: " + estadoOrquita + "  |  " + ultimoEvento,
                    14,
                    36
            );

            dibujarLeyendaCompacta(g2, w - 210, 14);

            int cx = w / 2;
            int cy = h - 16;
            int radioMax = Math.max(75, Math.min(w / 2 - 36, h - 58));

            int aperturaTotal = 84;
            int anguloInicioArco = 90 - (aperturaTotal / 2);
            GradientPaint gradCono = new GradientPaint(
                    cx, cy - radioMax, new Color(45, 212, 191, 24),
                    cx, cy, new Color(45, 212, 191, 4)
            );
            g2.setPaint(gradCono);
            g2.fillArc(cx - radioMax, cy - radioMax, radioMax * 2, radioMax * 2, anguloInicioArco, aperturaTotal);

            g2.setFont(new Font("SansSerif", Font.PLAIN, 10));
            for (int cm = 10; cm <= maxCm; cm += 10) {
                int r = (int) ((cm / (double) maxCm) * radioMax);
                g2.setStroke(new BasicStroke(1.0f));
                g2.setColor(GRID_LINEA);
                g2.drawArc(cx - r, cy - r, r * 2, r * 2, anguloInicioArco, aperturaTotal);

                g2.setColor(new Color(100, 116, 139));
                g2.drawString(cm + " cm", cx + r - 30, cy - 4);
            }

            double[] sectores = {-42.0, 0.0, 42.0};
            for (double ang : sectores) {
                double rad = Math.toRadians(ang - 90.0);
                int x2 = cx + (int) (Math.cos(rad) * radioMax);
                int y2 = cy + (int) (Math.sin(rad) * radioMax);
                g2.setStroke(new BasicStroke(1.0f));
                g2.setColor(GRID_LINEA);
                g2.drawLine(cx, cy, x2, y2);
            }

            double origenAnguloS1 = -12.0;
            double radOrigenS1 = Math.toRadians(origenAnguloS1 - 90.0);
            int s1OriginX = cx + (int) (Math.cos(radOrigenS1) * 10);
            int s1OriginY = cy + (int) (Math.sin(radOrigenS1) * 10);

            for (OndaSonar onda : ondasSonarS1) {
                int rDestino = (int) ((onda.distanciaCm / (double) maxCm) * radioMax);
                int rActual = Math.max(8, (int) (rDestino * Math.min(1.0, onda.progreso)));
                float alpha = (float) Math.max(0.0, 0.85 * (1.0 - (onda.progreso / 1.25)));

                Composite compPrev = g2.getComposite();
                g2.setComposite(AlphaComposite.getInstance(AlphaComposite.SRC_OVER, alpha));

                g2.setStroke(new BasicStroke(2.2f));
                g2.setColor(SONAR_TEAL);
                int arcoSpan = 56;
                int arcoStart = (int) Math.round(90.0 - onda.anguloDeg - (arcoSpan / 2.0));
                g2.drawArc(s1OriginX - rActual, s1OriginY - rActual, rActual * 2, rActual * 2, arcoStart, arcoSpan);

                if (onda.progreso >= 0.80) {
                    double radEco = Math.toRadians(onda.anguloDeg - 90.0);
                    int ecoX = cx + (int) (Math.cos(radEco) * rDestino);
                    int ecoY = cy + (int) (Math.sin(radEco) * rDestino);
                    int rPulso = 4 + (int) ((onda.progreso - 0.80) * 34);

                    g2.setStroke(new BasicStroke(1.6f));
                    g2.setColor(SEGURO_VERDE);
                    g2.drawOval(ecoX - rPulso, ecoY - rPulso, rPulso * 2, rPulso * 2);
                }

                g2.setComposite(compPrev);
            }

            double radHaz = Math.toRadians(anguloBarrido - 90.0);
            int hx = cx + (int) (Math.cos(radHaz) * radioMax);
            int hy = cy + (int) (Math.sin(radHaz) * radioMax);
            g2.setStroke(new BasicStroke(1.8f));
            g2.setColor(HAZ_AZUL);
            g2.drawLine(cx, cy, hx, hy);

            if (distS1 > 0) {
                double d1Clamped = Math.min(distS1, maxCm);
                int r1 = (int) ((d1Clamped / maxCm) * radioMax);
                double rad1 = Math.toRadians(-12.0 - 90.0);
                int x1 = cx + (int) (Math.cos(rad1) * r1);
                int y1 = cy + (int) (Math.sin(rad1) * r1);

                g2.setColor(SONAR_TEAL);
                g2.fillOval(x1 - 5, y1 - 5, 10, 10);
                g2.setColor(Color.WHITE);
                g2.drawString("S1 " + distS1 + "cm", x1 - 44, y1 - 6);
            }

            if (distS2 > 0) {
                double d2Clamped = Math.min(distS2, maxCm);
                int r2 = (int) ((d2Clamped / maxCm) * radioMax);
                double rad2 = Math.toRadians(12.0 - 90.0);
                int x2 = cx + (int) (Math.cos(rad2) * r2);
                int y2 = cy + (int) (Math.sin(rad2) * r2);

                g2.setColor(SENSOR2_AMBAR);
                g2.fillOval(x2 - 5, y2 - 5, 10, 10);
                g2.setColor(Color.WHITE);
                g2.drawString("S2 " + distS2 + "cm", x2 + 8, y2 - 6);
            }

            if (distActiva > 0) {
                double dActClamped = Math.min(distActiva, maxCm);
                int rAct = (int) ((dActClamped / maxCm) * radioMax);
                int ax = cx + (int) (Math.cos(radHaz) * rAct);
                int ay = cy + (int) (Math.sin(radHaz) * rAct);

                boolean enZonaSegura = (distActiva >= 5 && distActiva <= 9);
                Color colorPunto = enZonaSegura
                        ? SEGURO_VERDE
                        : (distActiva <= 28 ? ALERTA_ROJO : HAZ_AZUL);

                g2.setColor(colorPunto);
                g2.fillOval(ax - 6, ay - 6, 12, 12);
                g2.setColor(Color.WHITE);
                g2.setFont(new Font("SansSerif", Font.BOLD, 11));
                String etiquetaActiva = distActiva + " cm" + (enZonaSegura ? " [SEGURO]" : "");
                g2.drawString(etiquetaActiva, ax + 10, ay + 4);
            }

            g2.setColor(new Color(71, 85, 105));
            g2.fillRoundRect(cx - 18, cy - 6, 36, 12, 6, 6);

            g2.dispose();
        }

        private void dibujarLeyendaCompacta(Graphics2D g2, int x, int y) {
            g2.setFont(new Font("SansSerif", Font.PLAIN, 10));
            g2.setColor(SONAR_TEAL);
            g2.fillOval(x, y, 7, 7);
            g2.setColor(TEXTO_SUAVE);
            g2.drawString("Sonar S1", x + 11, y + 7);

            g2.setColor(SENSOR2_AMBAR);
            g2.fillOval(x + 68, y, 7, 7);
            g2.setColor(TEXTO_SUAVE);
            g2.drawString("Sensor 2", x + 79, y + 7);

            g2.setColor(SEGURO_VERDE);
            g2.fillOval(x + 132, y, 7, 7);
            g2.setColor(TEXTO_SUAVE);
            g2.drawString("5-9cm", x + 143, y + 7);
        }
    }

    // =====================================================
    // HELPERS DE INTERFAZ Y CIERRE
    // =====================================================

    public void agregarLog(String mensaje) {
        SwingUtilities.invokeLater(() -> {
            areaLog.append(mensaje + "\n");
            areaLog.setCaretPosition(areaLog.getDocument().getLength());
        });
    }

    private void actualizarEstadoServidor(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoServidor.setText(texto));
    }

    private void actualizarEstadoSensor(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoSensor.setText(texto));
    }

    private void actualizarDistancia(double distancia) {
        SwingUtilities.invokeLater(() ->
                lblDistancia.setText(String.format(Locale.US, "Distancia activa: %.2f cm", distancia)));
    }

    private void actualizarEstadoBluetooth(String texto) {
        SwingUtilities.invokeLater(() -> lblEstadoBluetooth.setText(texto));
    }

    public void detenerServidor() {
        servidorActivo = false;
        detenerTimerSonar();
        lectorBluetooth.detener();

        try {
            if (servidorSocket != null && !servidorSocket.isClosed()) {
                servidorSocket.close();
            }
        } catch (Exception e) {
            agregarLog("Error cerrando servidor: " + e.getMessage());
        }
    }

    @Override
    public void dispose() {
        detenerServidor();
        clasificador.close();
        super.dispose();
    }
}